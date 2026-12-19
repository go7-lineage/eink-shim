// SPDX-License-Identifier: GPL-2.0-only

#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/pm_wakeup.h>

#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_drv.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem_atomic_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_gem_shmem_helper.h>
#include <drm/drm_managed.h>
#include <drm/drm_modeset_helper_vtables.h>
#include <drm/drm_probe_helper.h>

#include "onyx_epd_drv.h"

bool epd_param_settle_full;
module_param_named(settle_full, epd_param_settle_full, bool, 0644);
MODULE_PARM_DESC(settle_full, "redraw after fast frames as a full update, with a flash, instead of a partial one");

bool epd_param_grey_dither = true;
module_param_named(grey_dither, epd_param_grey_dither, bool, 0644);
MODULE_PARM_DESC(grey_dither, "Normal/Regal/Night: dither pictures to the 16 grey levels with blue noise fixed to the screen, as stock's SurfaceFlinger, leaving near-black and near-white alone");

static bool fast_dither;
module_param(fast_dither, bool, 0644);
MODULE_PARM_DESC(fast_dither, "dither the fast frames of Normal/Regal/Night animations, as before, instead of plain black and white");

static bool burst_a2;
module_param(burst_a2, bool, 0644);
MODULE_PARM_DESC(burst_a2, "Normal/Regal/Night: draw animations with fast A2 frames and a redraw after, as before, instead of jumps with the mode's waveform");

static bool night_normal;
module_param(night_normal, bool, 0644);
MODULE_PARM_DESC(night_normal, "Night: draw changes with GC16 as Normal does, instead of night Regal");

static bool compare_thread = true;
module_param(compare_thread, bool, 0644);
MODULE_PARM_DESC(compare_thread, "compare each frame on the driver's input thread instead of inside the display commit");

static const u32 epd_formats[] = {
	DRM_FORMAT_ABGR8888, DRM_FORMAT_XBGR8888, DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888,
};

bool epd_fb_bgr(const struct drm_framebuffer *fb)
{
	return fb->format->format == DRM_FORMAT_ARGB8888 || fb->format->format == DRM_FORMAT_XRGB8888;
}

static const struct drm_plane_funcs epd_plane_funcs = {
	.update_plane = drm_atomic_helper_update_plane,
	.disable_plane = drm_atomic_helper_disable_plane,
	.destroy = drm_plane_cleanup,
	DRM_GEM_SHADOW_PLANE_FUNCS,
};

static int epd_plane_atomic_check(struct drm_plane *plane, struct drm_atomic_state *state)
{
	struct drm_plane_state *ps = drm_atomic_get_new_plane_state(state, plane);
	struct drm_crtc_state *cs = NULL;

	if (ps->crtc)
		cs = drm_atomic_get_new_crtc_state(state, ps->crtc);
	return drm_atomic_helper_check_plane_state(ps, cs, DRM_PLANE_NO_SCALING, DRM_PLANE_NO_SCALING,
						   false, true);
}

static bool epd_crtc_turning_on(struct drm_atomic_state *state, struct drm_crtc *crtc)
{
	struct drm_crtc_state *old_cs, *new_cs;

	if (!crtc)
		return false;
	old_cs = drm_atomic_get_old_crtc_state(state, crtc);
	new_cs = drm_atomic_get_new_crtc_state(state, crtc);
	return old_cs && new_cs && new_cs->active && !old_cs->active;
}

static void epd_take_frame(struct onyx_epd *p, struct drm_framebuffer *fb, const u8 *vaddr, bool full)
{
	size_t len = fb->obj[0]->size - fb->offsets[0];
	struct epd_request r[EPD_UI_MAX_RECTS];
	u64 t0;
	int cut, n;

	if (full) {
		epd_ui_gc_request(r, EPD_W, EPD_H);
		epd_submit(p, r, 1, vaddr, fb->pitches[0], epd_fb_bgr(fb));
		epd_ui_seed_grey(&p->ui, epd_now_ms());
		return;
	}
	t0 = ktime_get_ns();
	p->ui_cfg.settle_full = READ_ONCE(epd_param_settle_full);
	p->ui_cfg.fast_dither = READ_ONCE(fast_dither);
	p->ui_cfg.burst_a2 = READ_ONCE(burst_a2);
	p->ui_cfg.grey_dither = READ_ONCE(epd_param_grey_dither);
	p->ui_cfg.night_normal = READ_ONCE(night_normal);
	n = epd_ui_frame_grey(&p->ui, &p->ui_cfg, vaddr, fb->pitches[0], len, p->pl.in, EPD_W, epd_fb_bgr(fb), p->lut,
			      epd_now_ms(), r, &cut);
	p->ui_us_last = div_u64(ktime_get_ns() - t0, 1000);
	p->ui_us_max = max(p->ui_us_max, p->ui_us_last);
	p->ui_frames++;
	if (!n)
		return;
	p->ui_updates++;
	p->ui_rects += (u64)n;
	if (cut >= 0) {
		mutex_lock(&p->lock);
		epd_set_cut(p, cut);
		mutex_unlock(&p->lock);
	}
	epd_submit_drawn(p, r, n);
	mod_delayed_work(system_unbound_wq, &p->ui_work, 0);
}

void epd_in_flush(struct onyx_epd *p)
{
	if (!wait_event_timeout(p->in_wq, !READ_ONCE(p->in_fb), msecs_to_jiffies(EPD_DRAIN_MS)))
		drm_warn(&p->drm, "input thread still has a frame after %d ms\n", EPD_DRAIN_MS);
}

static void epd_in_frame(struct onyx_epd *p, struct drm_framebuffer *fb)
{
	struct iosys_map map[DRM_FORMAT_MAX_PLANES], data[DRM_FORMAT_MAX_PLANES];
	bool mapped = false;
	const u8 *vaddr;
	int idx;

	if (!drm_dev_enter(&p->drm, &idx))
		return;
	if (drm_gem_fb_begin_cpu_access(fb, DMA_FROM_DEVICE)) {
		mutex_lock(&p->in_lock);
		if (p->in_full)
			p->sleep.shown = true;
		mutex_unlock(&p->in_lock);
		goto exit;
	}
	mutex_lock(&p->in_lock);
	vaddr = epd_fb_cached(p, fb);
	if (vaddr) {
		p->ui_cached++;
	} else {
		mutex_unlock(&p->in_lock);
		mapped = !drm_gem_fb_vmap(fb, map, data);
		vaddr = mapped ? data[0].vaddr : NULL;
		mutex_lock(&p->in_lock);
	}
	if (vaddr)
		epd_take_frame(p, fb, vaddr, p->in_full);
	else if (p->in_full)
		p->sleep.shown = true;
	mutex_unlock(&p->in_lock);
	if (mapped)
		drm_gem_fb_vunmap(fb, map);
	drm_gem_fb_end_cpu_access(fb, DMA_FROM_DEVICE);
	wake_up(&p->wq);
exit:
	drm_dev_exit(idx);
}

int epd_in_thread(void *data)
{
	struct onyx_epd *p = data;
	struct drm_framebuffer *fb;

	while (!kthread_should_stop()) {
		wait_event_interruptible(p->in_wq, kthread_should_stop() || READ_ONCE(p->in_fb));
		fb = READ_ONCE(p->in_fb);
		if (!fb)
			continue;
		epd_in_frame(p, fb);
		drm_framebuffer_put(fb);
		WRITE_ONCE(p->in_fb, NULL);
		wake_up(&p->in_wq);
	}
	fb = xchg(&p->in_fb, NULL);
	if (fb)
		drm_framebuffer_put(fb);
	wake_up(&p->in_wq);
	return 0;
}

static void epd_plane_atomic_update(struct drm_plane *plane, struct drm_atomic_state *state)
{
	struct onyx_epd *p = to_epd(plane->dev);
	struct drm_plane_state *ps = drm_atomic_get_new_plane_state(state, plane);
	struct drm_shadow_plane_state *s = to_drm_shadow_plane_state(ps);
	struct drm_framebuffer *fb = ps->fb;
	enum epd_sleep_action sf;
	bool turning_on, access = false;
	const u8 *vaddr, *fast;
	int idx;

	wait_event(p->in_wq, !READ_ONCE(p->in_fb));
	if (!fb || !ps->visible || !drm_dev_enter(plane->dev, &idx))
		return;
	turning_on = epd_crtc_turning_on(state, ps->crtc);
	if (!turning_on)
		epd_link_hint(p);
	mutex_lock(&p->in_lock);
	sf = epd_sleep_frame(&p->sleep, turning_on);
	if (sf == EPD_SLEEP_SKIP)
		goto unlock;
	epd_power_hint(p);
	if (READ_ONCE(compare_thread)) {
		drm_framebuffer_get(fb);
		p->in_full = sf == EPD_SLEEP_FULL;
		WRITE_ONCE(p->in_fb, fb);
		wake_up(&p->in_wq);
		goto unlock;
	}
	access = !drm_gem_fb_begin_cpu_access(fb, DMA_FROM_DEVICE);
	if (!access) {
		if (sf == EPD_SLEEP_FULL)
			p->sleep.shown = true;
		goto unlock;
	}
	vaddr = s->data[0].vaddr;
	fast = epd_fb_cached(p, fb);
	if (fast) {
		vaddr = fast;
		p->ui_cached++;
	}
	epd_take_frame(p, fb, vaddr, sf == EPD_SLEEP_FULL);
unlock:
	mutex_unlock(&p->in_lock);
	if (access)
		drm_gem_fb_end_cpu_access(fb, DMA_FROM_DEVICE);
	wake_up(&p->wq);
	drm_dev_exit(idx);
}

static const struct drm_plane_helper_funcs epd_plane_helper_funcs = {
	DRM_GEM_SHADOW_PLANE_HELPER_FUNCS,
	.atomic_check = epd_plane_atomic_check,
	.atomic_update = epd_plane_atomic_update,
};

void epd_touch_wake_update(struct onyx_epd *p)
{
	if (p->touch && device_can_wakeup(p->touch))
		device_set_wakeup_enable(p->touch, READ_ONCE(p->crtc_on) && READ_ONCE(p->touch_wake));
}

static void epd_crtc_atomic_enable(struct drm_crtc *crtc, struct drm_atomic_state *state)
{
	struct onyx_epd *p = to_epd(crtc->dev);

	WRITE_ONCE(p->crtc_on, true);
	epd_touch_wake_update(p);
}

static void epd_crtc_atomic_disable(struct drm_crtc *crtc, struct drm_atomic_state *state)
{
	struct onyx_epd *p = to_epd(crtc->dev);
	struct epd_request r;
	int idx;

	WRITE_ONCE(p->crtc_on, false);
	epd_touch_wake_update(p);
	if (!drm_dev_enter(crtc->dev, &idx))
		return;
	epd_in_flush(p);
	mutex_lock(&p->in_lock);
	if (epd_sleep_off(&p->sleep)) {
		epd_ui_gc_request(&r, EPD_W, EPD_H);
		pm_wakeup_ws_event(p->ws, EPD_WAKE_MS, false);
		epd_link_hint(p);
		epd_submit_grey(p, &r, p->sleep_fw->data);
	}
	mutex_unlock(&p->in_lock);
	wake_up(&p->wq);
	drm_dev_exit(idx);
}

static const struct drm_crtc_helper_funcs epd_crtc_helper_funcs = {
	.atomic_check = drm_crtc_helper_atomic_check,
	.atomic_enable = epd_crtc_atomic_enable,
	.atomic_disable = epd_crtc_atomic_disable,
};

static const struct drm_crtc_funcs epd_crtc_funcs = {
	.reset = drm_atomic_helper_crtc_reset,
	.destroy = drm_crtc_cleanup,
	.set_config = drm_atomic_helper_set_config,
	.page_flip = drm_atomic_helper_page_flip,
	.atomic_duplicate_state = drm_atomic_helper_crtc_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_crtc_destroy_state,
};

static const struct drm_encoder_funcs epd_encoder_funcs = {
	.destroy = drm_encoder_cleanup,
};

static const struct drm_display_mode epd_mode = {
	DRM_MODE_INIT(40, EPD_W, EPD_H, 107, 142),
};

static int epd_connector_get_modes(struct drm_connector *connector)
{
	return drm_connector_helper_get_modes_fixed(connector, &epd_mode);
}

static const struct drm_connector_helper_funcs epd_connector_helper_funcs = {
	.get_modes = epd_connector_get_modes,
};

static const struct drm_connector_funcs epd_connector_funcs = {
	.reset = drm_atomic_helper_connector_reset,
	.fill_modes = drm_helper_probe_single_connector_modes,
	.destroy = drm_connector_cleanup,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static const struct drm_mode_config_funcs epd_mode_config_funcs = {
	.fb_create = drm_gem_fb_create_with_dirty,
	.atomic_check = drm_atomic_helper_check,
	.atomic_commit = drm_atomic_helper_commit,
};

DEFINE_DRM_GEM_FOPS(epd_fops);

const struct drm_driver epd_drm_driver = {
	.driver_features = DRIVER_MODESET | DRIVER_GEM | DRIVER_ATOMIC,
	.name = "onyx-epd",
	.desc = "Onyx Boox Go 7 e-ink",
	.major = 1,
	.minor = 0,
	DRM_GEM_SHMEM_DRIVER_OPS,
	.fops = &epd_fops,
};

int epd_modeset_init(struct onyx_epd *p)
{
	struct drm_device *drm = &p->drm;
	int ret;

	ret = drmm_mode_config_init(drm);
	if (ret)
		return ret;
	drm->mode_config.min_width = EPD_W;
	drm->mode_config.max_width = EPD_W;
	drm->mode_config.min_height = EPD_H;
	drm->mode_config.max_height = EPD_H;
	drm->mode_config.preferred_depth = 24;
	drm->mode_config.funcs = &epd_mode_config_funcs;

	ret = drm_universal_plane_init(drm, &p->plane, 0, &epd_plane_funcs, epd_formats,
				       ARRAY_SIZE(epd_formats), NULL, DRM_PLANE_TYPE_PRIMARY, NULL);
	if (ret)
		return ret;
	drm_plane_helper_add(&p->plane, &epd_plane_helper_funcs);

	ret = drm_crtc_init_with_planes(drm, &p->crtc, &p->plane, NULL, &epd_crtc_funcs, NULL);
	if (ret)
		return ret;
	drm_crtc_helper_add(&p->crtc, &epd_crtc_helper_funcs);

	ret = drm_encoder_init(drm, &p->encoder, &epd_encoder_funcs, DRM_MODE_ENCODER_NONE, NULL);
	if (ret)
		return ret;
	p->encoder.possible_crtcs = drm_crtc_mask(&p->crtc);

	ret = drm_connector_init(drm, &p->connector, &epd_connector_funcs, DRM_MODE_CONNECTOR_DPI);
	if (ret)
		return ret;
	drm_connector_helper_add(&p->connector, &epd_connector_helper_funcs);
	ret = drm_connector_attach_encoder(&p->connector, &p->encoder);
	if (ret)
		return ret;
	drm_mode_config_reset(drm);
	return 0;
}
