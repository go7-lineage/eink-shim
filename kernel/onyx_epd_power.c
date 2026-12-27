// SPDX-License-Identifier: GPL-2.0-only

#include <linux/input.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/device.h>
#include <linux/pm_qos.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

#include <drm/drm_print.h>

#include "onyx_epd_drv.h"
#include "core/epd_bootargs.h"

static bool hv = true;
module_param(hv, bool, 0644);
MODULE_PARM_DESC(hv, "switch the panel rails on for updates");

static unsigned int idle_ms = 500;
module_param(idle_ms, uint, 0644);

static int cpu_latency_us = 100;
module_param(cpu_latency_us, int, 0644);
MODULE_PARM_DESC(cpu_latency_us, "while the panel rails are on, keep CPUs out of idle states that take longer than this to leave; 0 = no limit");

static bool input_hint = true;
module_param(input_hint, bool, 0644);
MODULE_PARM_DESC(input_hint, "switch DSI link and panel rails on when a finger or a page key goes down");

static const char *const epd_rail_names[EPD_NRAILS] = { "v3p3", "display", "vcom" };

void epd_power_up(struct onyx_epd *p)
{
	u64 t0 = ktime_get_ns();
	s32 limit = READ_ONCE(cpu_latency_us);
	int i;

	cancel_delayed_work(&p->power_off);
	mutex_lock(&p->power_lock);
	if (p->powered || !hv || READ_ONCE(p->suspended))
		goto out;
	__pm_stay_awake(p->ws);
	cpu_latency_qos_update_request(&p->cpu_latency, limit > 0 ? limit : PM_QOS_DEFAULT_VALUE);
	for (i = 0; i < EPD_NRAILS; i++) {
		if (!p->rail[i])
			continue;
		p->rail_on[i] = !regulator_enable(p->rail[i]);
		if (!p->rail_on[i])
			drm_warn(&p->drm, "%s on failed\n", epd_rail_names[i]);
	}
	WRITE_ONCE(p->powered, true);
	epd_stat(&p->st_power, t0);
out:
	mutex_unlock(&p->power_lock);
}

void epd_power_down(struct onyx_epd *p)
{
	int i;

	mutex_lock(&p->power_lock);
	if (p->powered) {
		for (i = EPD_NRAILS - 1; i >= 0; i--) {
			if (p->rail_on[i])
				regulator_disable(p->rail[i]);
			p->rail_on[i] = false;
		}
		WRITE_ONCE(p->powered, false);
		cpu_latency_qos_update_request(&p->cpu_latency, PM_QOS_DEFAULT_VALUE);
		__pm_relax(p->ws);
	}
	mutex_unlock(&p->power_lock);
}

void epd_power_off_later(struct onyx_epd *p)
{
	if (READ_ONCE(p->powered))
		schedule_delayed_work(&p->power_off, msecs_to_jiffies(idle_ms));
}

void epd_power_hint(struct onyx_epd *p)
{
	if (epd_output_ready(p) && !READ_ONCE(p->powered) && !READ_ONCE(p->suspended))
		queue_work(system_unbound_wq, &p->power_hint);
}

void epd_power_hint_work(struct work_struct *w)
{
	struct onyx_epd *p = container_of(w, struct onyx_epd, power_hint);

	epd_power_up(p);
	epd_power_off_later(p);
}

void epd_input_hint_work(struct work_struct *w)
{
	struct onyx_epd *p = container_of(w, struct onyx_epd, hint_work);

	if (!READ_ONCE(p->crtc_on))
		return;
	epd_link_hint(p);
	epd_power_hint(p);
}

static void epd_input_event(struct input_handle *handle, unsigned int type, unsigned int code, int value)
{
	struct onyx_epd *p = handle->handler->private;

	if (type == EV_KEY && value == 1 && READ_ONCE(input_hint))
		queue_work(system_unbound_wq, &p->hint_work);
}

static int epd_input_connect(struct input_handler *handler, struct input_dev *dev,
			     const struct input_device_id *id)
{
	struct input_handle *handle;
	int ret;

	handle = kzalloc(sizeof(*handle), GFP_KERNEL);
	if (!handle)
		return -ENOMEM;
	handle->dev = dev;
	handle->handler = handler;
	handle->name = "onyx-epd";
	ret = input_register_handle(handle);
	if (ret)
		goto err_free;
	ret = input_open_device(handle);
	if (ret)
		goto err_unregister;
	return 0;

err_unregister:
	input_unregister_handle(handle);
err_free:
	kfree(handle);
	return ret;
}

static void epd_input_disconnect(struct input_handle *handle)
{
	input_close_device(handle);
	input_unregister_handle(handle);
	kfree(handle);
}

static const struct input_device_id epd_input_ids[] = {
	{
		.flags = INPUT_DEVICE_ID_MATCH_EVBIT | INPUT_DEVICE_ID_MATCH_KEYBIT,
		.evbit = { BIT_MASK(EV_KEY) },
		.keybit = { [BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH) },
	},
	{
		.flags = INPUT_DEVICE_ID_MATCH_EVBIT | INPUT_DEVICE_ID_MATCH_KEYBIT,
		.evbit = { BIT_MASK(EV_KEY) },
		.keybit = { [BIT_WORD(KEY_VOLUMEDOWN)] = BIT_MASK(KEY_VOLUMEDOWN) },
	},
	{ }
};

int epd_input_hint_init(struct onyx_epd *p)
{
	p->input_handler.event = epd_input_event;
	p->input_handler.connect = epd_input_connect;
	p->input_handler.disconnect = epd_input_disconnect;
	p->input_handler.name = "onyx-epd";
	p->input_handler.id_table = epd_input_ids;
	p->input_handler.private = p;
	return input_register_handler(&p->input_handler);
}

void epd_input_hint_exit(struct onyx_epd *p)
{
	input_unregister_handler(&p->input_handler);
	cancel_work_sync(&p->hint_work);
}

void epd_power_off_work(struct work_struct *w)
{
	struct onyx_epd *p = container_of(to_delayed_work(w), struct onyx_epd, power_off);
	bool idle;

	mutex_lock(&p->lock);
	idle = (!p->eng || !epd_engine_busy(p->eng)) && epd_out_idle(p);
	if (idle)
		epd_power_down(p);
	else if (!p->eng || !epd_engine_busy(p->eng))	/* last frames still going out */
		schedule_delayed_work(&p->power_off, msecs_to_jiffies(idle_ms));
	mutex_unlock(&p->lock);
}

static void epd_set_vcom(struct onyx_epd *p)
{
	struct regulator *vcom = p->rail[EPD_VCOM];
	const char *args;
	int ret, step;
	u32 uv;

	if (!vcom || !of_chosen || of_property_read_string(of_chosen, "bootargs", &args))
		return;
	ret = epd_bootargs_vcom(args, &uv);
	if (ret == -ENOENT)
		return;
	if (ret) {
		drm_warn(&p->drm, "bad VCOM in the bootloader's arguments: %d\n", ret);
		return;
	}
	step = max_t(int, regulator_get_linear_step(vcom), 1);
	if (regulator_set_voltage(vcom, (int)uv - step + 1, (int)uv))
		drm_warn(&p->drm, "can't set VCOM %u uV\n", uv);
	else
		drm_info(&p->drm, "VCOM %u uV from the bootloader\n", uv);
}

static struct regulator *epd_supply(struct device *dev, const char *name)
{
	struct regulator *r = devm_regulator_get_optional(dev, name);

	if (IS_ERR(r) && PTR_ERR(r) == -ENODEV)
		return NULL;
	return r;
}

static void epd_cpu_latency_remove(void *data)
{
	cpu_latency_qos_remove_request(data);
}

int epd_power_init(struct onyx_epd *p)
{
	struct device *dev = p->drm.dev;
	int i;

	for (i = 0; i < EPD_NRAILS; i++) {
		p->rail[i] = epd_supply(dev, epd_rail_names[i]);
		if (IS_ERR(p->rail[i]))
			return dev_err_probe(dev, PTR_ERR(p->rail[i]), "%s-supply\n", epd_rail_names[i]);
	}
	epd_set_vcom(p);
	cpu_latency_qos_add_request(&p->cpu_latency, PM_QOS_DEFAULT_VALUE);
	return devm_add_action_or_reset(dev, epd_cpu_latency_remove, &p->cpu_latency);
}
