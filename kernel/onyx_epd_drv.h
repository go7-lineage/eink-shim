/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ONYX_EPD_DRV_H
#define ONYX_EPD_DRV_H

#include <linux/input.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/pm_qos.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

#include <drm/drm_client.h>
#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_device.h>
#include <drm/drm_encoder.h>
#include <drm/drm_plane.h>

#include "core/epd_convert.h"
#include "core/epd_engine.h"
#include "core/epd_gamma.h"
#include "core/epd_plane.h"
#include "core/epd_ring.h"
#include "core/epd_sleep.h"
#include "core/epd_ui.h"

#define EPD_W		1264
#define EPD_H		1680
#define EPD_NBUF	EPD_RING_BUFS

#define EPD_NMAP	4
#define EPD_WAKE_MS	750
#define EPD_DRAIN_MS	500
#define EPD_MAP_PAGES	4096

struct epd_fbmap {
	struct drm_gem_object *obj;
	struct sg_table *sgt;
	void *vaddr;
	u64 used;
};

enum { EPD_V3P3, EPD_DISPLAY, EPD_VCOM, EPD_NRAILS };

struct onyx_epd {
	struct drm_device drm;
	struct drm_plane plane;
	struct drm_crtc crtc;
	struct drm_encoder encoder;
	struct drm_connector connector;

	struct mutex lock;
	struct mutex in_lock;
	struct epd_engine *eng;
	const struct firmware *fw;
	const struct firmware *sleep_fw;
	const struct firmware *poweroff_fw;
	struct epd_plane pl;
	struct epd_fbmap fbmap[EPD_NMAP];
	u64 fbmap_seq;
	struct page **fbmap_pages;
	u32 cut;

	struct epd_ui ui;
	struct epd_ui_cfg ui_cfg;
	struct epd_levels levels;
	bool gamma_on;
	const u8 *lut;
	u8 lut_buf[256];
	struct delayed_work ui_work;
	u64 ui_frames, ui_updates, ui_passes, ui_rects, ui_cached;
	u32 ui_us_last, ui_us_max;
	struct epd_sleep sleep;

	struct epd_stat { u32 last, max; u64 sum, n; } st_tick, st_copy, st_commit, st_link, st_power, st_first;
	struct epd_stat st_period, st_stream;
	u64 late;
	u64 t_start;
	int tick_cpu;

	struct device_node *dsi_np;
	struct device *touch;
	bool touch_wake;
	bool crtc_on;
	struct drm_client_dev client;
	bool client_ok;
	struct mutex link_lock;
	bool link_on;
	bool link_primed;
	struct drm_client_buffer *buf[EPD_NBUF];
	void *buf_vaddr[EPD_NBUF];
	u8 *buf_rows[EPD_NBUF];
	bool buf_more[EPD_NBUF];
	bool prev_more;
	u32 *frame;

	struct task_struct *out_thread;
	wait_queue_head_t out_wq;
	spinlock_t out_lock;
	struct epd_ring ring;
	u32 *tmpl;
	u64 frame_ns;
	struct epd_pacer pace;

	struct task_struct *thread;
	wait_queue_head_t wq;
	bool kick;
	bool cleared;
	bool frame_ready;
	bool suspended;
	struct notifier_block pm_nb;
	struct notifier_block reboot_nb;

	struct regulator *rail[EPD_NRAILS];
	bool rail_on[EPD_NRAILS];
	bool powered;
	struct mutex power_lock;
	struct pm_qos_request cpu_latency;
	struct delayed_work power_off;
	struct work_struct power_hint;
	struct work_struct hint_work;
	struct input_handler input_handler;
	struct delayed_work link_off;
	struct delayed_work setup;
	int tries;
	struct delayed_work temp_work;
	int temp_mc;
	int temp_err;
	u64 frames;

	struct class *cls;
	struct device *sysdev;
	struct wakeup_source *ws;
};

static inline struct onyx_epd *to_epd(struct drm_device *drm)
{
	return container_of(drm, struct onyx_epd, drm);
}

static inline bool epd_output_ready(struct onyx_epd *p)
{
	return smp_load_acquire(&p->client_ok);
}

extern bool epd_param_settle_full;
extern bool epd_param_grey_dither;
extern bool epd_param_swap_rg;
extern const struct drm_driver epd_drm_driver;
extern const struct attribute_group *epd_groups[];

void epd_stat(struct epd_stat *s, u64 t0);

int epd_power_init(struct onyx_epd *p);
void epd_power_up(struct onyx_epd *p);
void epd_power_down(struct onyx_epd *p);
void epd_power_off_later(struct onyx_epd *p);
void epd_power_off_work(struct work_struct *w);
void epd_power_hint(struct onyx_epd *p);
void epd_power_hint_work(struct work_struct *w);
void epd_input_hint_work(struct work_struct *w);
int epd_input_hint_init(struct onyx_epd *p);
void epd_input_hint_exit(struct onyx_epd *p);

void epd_temp_init(struct onyx_epd *p);
void epd_temp_start(struct onyx_epd *p);
void epd_temp_stop(struct onyx_epd *p);
int epd_temp_emit(struct onyx_epd *p, char *buf, int at);

struct drm_device *epd_dsi_drm_device(struct device_node *dsi_np);
int epd_setup_output(struct onyx_epd *p);
void epd_link_off(struct onyx_epd *p);
void epd_link_off_work(struct work_struct *w);
void epd_link_hint(struct onyx_epd *p);
bool epd_out_idle(struct onyx_epd *p);
void epd_out_drain(struct onyx_epd *p);
void epd_queue_frame(struct onyx_epd *p, const u8 *rows, bool more);
int epd_out_thread(void *data);

const u8 *epd_fb_cached(struct onyx_epd *p, struct drm_framebuffer *fb);
void epd_fbmap_free(void *data);
void epd_submit(struct onyx_epd *p, const struct epd_request *r, int n, const u8 *rgba, u32 pitch, bool bgr);
void epd_submit_drawn(struct onyx_epd *p, const struct epd_request *r, int n);
void epd_submit_grey(struct onyx_epd *p, const struct epd_request *r, const u8 *grey);
void epd_start(struct onyx_epd *p);
void epd_redraw(struct onyx_epd *p);
void epd_touch_wake_update(struct onyx_epd *p);
void epd_ui_work(struct work_struct *work);
u64 epd_now_ms(void);
void epd_set_cut(struct onyx_epd *p, u32 cut);

bool epd_fb_bgr(const struct drm_framebuffer *fb);
int epd_modeset_init(struct onyx_epd *p);

#endif
