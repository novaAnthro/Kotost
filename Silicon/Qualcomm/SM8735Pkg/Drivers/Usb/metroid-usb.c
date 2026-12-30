// SPDX-License-Identifier: GPL-2.0-only
/* One built-in RAM-only peripheral. PHY programming is done by Linux. */
#include <linux/delay.h>
#include <soc/qcom/cmd-db.h>
#include <soc/qcom/rpmh.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/mutex.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>

#include <linux/spinlock.h>
#include "metroid-usb-seq.h"
#include "metroid-events.h"
#include "metroid-observe.h"

/* A single built-in DWC3 instance on Metroid. Keep USB service paths
 * bounded. Readers format a snapshot after dropping the lock.
 */
static DEFINE_SPINLOCK(event_lock);
static struct metroid_stats stats;

void metroid_event(u32 raw)
{
	unsigned long flags;

	spin_lock_irqsave(&event_lock, flags);
	metroid_count_event(&stats, raw);
	spin_unlock_irqrestore(&event_lock, flags);
}

void metroid_setup(u32 type, u32 request, u32 value, u32 length)
{
	unsigned long flags;

	spin_lock_irqsave(&event_lock, flags);
	metroid_count_setup(&stats, type, request, value, length);
	spin_unlock_irqrestore(&event_lock, flags);
}

void metroid_data(u32 direction, u32 bytes)
{
	unsigned long flags;

	spin_lock_irqsave(&event_lock, flags);
	stats.direction = direction;
	stats.bytes = bytes;
	spin_unlock_irqrestore(&event_lock, flags);
}

void metroid_start(int ret)
{
	unsigned long flags;

	spin_lock_irqsave(&event_lock, flags);
	metroid_count_start(&stats, ret);
	spin_unlock_irqrestore(&event_lock, flags);
}

static int events_show(struct seq_file *m, void *unused)
{
	struct metroid_stats s;
	unsigned long flags;

	spin_lock_irqsave(&event_lock, flags);
	s = stats;
	spin_unlock_irqrestore(&event_lock, flags);
	seq_printf(m, "EV %u zero %u bad %u first %08x last %08x\n",
		   s.total, s.zero, s.invalid, s.first_bad, s.last);
	seq_printf(m, "RST %u CON %u DIS %u SETUP %u DESC %u ADDR %u CFG %u\n",
		   s.reset, s.connect, s.disconnect, s.setup, s.desc, s.addr, s.cfg);
	seq_printf(m, "EP0 start %u done %u err %u data %s %u req %04x/%04x/%u\n",
		   s.submit, s.done, s.errors, s.direction ? "IN" : "OUT", s.bytes,
		   s.request, s.value, s.length);
	return 0;
}

static DEFINE_MUTEX(report_lock);
static char report[76] = "waiting for handoff";
static bool populated;

static int usb_show(struct seq_file *m, void *data)
{
	struct device_node *node;
	struct platform_device *core;

	if (!mutex_trylock(&report_lock)) {
		seq_puts(m, "handoff in progress\n");
		return 0;
	}
	if (populated) {
		node = of_find_node_by_path("/usb-handoff@139000/dwc3@a600000");
		core = node ? of_find_device_by_node(node) : NULL;
		of_node_put(node);
		if (core) {
			if (device_trylock(&core->dev)) {
				seq_printf(m, "%s %s ", dev_name(&core->dev),
					   device_is_bound(&core->dev) ? "bound" : "not bound");
				device_unlock(&core->dev);
			} else {
				seq_puts(m, "DWC3 busy ");
			}
			put_device(&core->dev);
		} else {
			seq_puts(m, "no DWC3 child ");
		}
	}
	seq_printf(m, "%s\n", report);
	mutex_unlock(&report_lock);
	return 0;
}

static int metroid_usb_probe(struct platform_device *pdev)
{
	struct usb_hw h = {};
	struct device *dev = &pdev->dev;
	struct device_node *np;
	struct platform_device *client = NULL;
	int ret;

	if (!of_machine_is_compatible("nothing,metroid"))
		return -ENODEV;
	mutex_lock(&report_lock);
	populated = false;
	strscpy(report, "waiting for RPMh client", sizeof(report));
	np = of_parse_phandle(dev->of_node, "nothing,rpmh-client", 0);
	if (!np) {
		strscpy(report, "missing RPMh phandle", sizeof(report));
		ret = -EINVAL;
		goto put;
	}
	client = of_find_device_by_node(np);
	of_node_put(np);
	if (!client) {
		ret = -EPROBE_DEFER;
		goto put;
	}
	h.client = &client->dev;
	if (!h.client->parent ||
	    !of_device_is_compatible(h.client->parent->of_node, "qcom,rpmh-rsc") ||
	    !dev_get_drvdata(h.client->parent)) {
		ret = -EPROBE_DEFER;
		goto put;
	}
	h.gcc = devm_platform_ioremap_resource(pdev, 0);
	h.phy_bcr = devm_platform_ioremap_resource(pdev, 1);
	h.ref = devm_platform_ioremap_resource(pdev, 2);
	h.eud = devm_platform_ioremap_resource(pdev, 3);
	if (IS_ERR(h.gcc) || IS_ERR(h.phy_bcr) || IS_ERR(h.ref) || IS_ERR(h.eud)) {
		snprintf(report, sizeof(report), "USB resource mapping failed");
		ret = -ENODEV;
		goto put;
	}
	ret = prepare_usb(&h);
	if (ret) {
		snprintf(report, sizeof(report), "%s err %d initial %x", h.step, ret, h.before);
		dev_err(dev, "Metroid USB %s\n", report);
		goto put;
	}
	dev_info(dev, "Metroid USB target 38.4 MHz rails %x rep %u\n", h.before & 7, h.rep);
	ret = devm_of_platform_populate(dev);
	if (ret)
		snprintf(report, sizeof(report), "populate err %d", ret);
	else {
		populated = true;
		snprintf(report, sizeof(report), "rails %x rep %u ref %u slp %u",
			 h.before & 7, h.rep, h.ref_orig & 1, h.sleep_orig & 1);
	}
put:
	if (client)
		put_device(&client->dev);
	mutex_unlock(&report_lock);
	return ret;
}

static const struct of_device_id usb_ids[] = {
	{ .compatible = "nothing,metroid-usb-handoff" }, {}
};
static struct platform_driver usb_handoff = {
	.driver = { .name = "metroid-usb", .of_match_table = usb_ids,
		    .suppress_bind_attrs = true },
	.probe = metroid_usb_probe,
};
static int __init metroid_usb_init(void)
{
	if (!of_machine_is_compatible("nothing,metroid"))
		return 0;
	if (!proc_create_single("metroid_events", 0444, NULL, events_show))
		pr_warn("Metroid USB event stats unavailable\n");
	if (!proc_create_single("metroid_usb", 0444, NULL, usb_show))
		pr_warn("Metroid USB status unavailable\n");
	return platform_driver_register(&usb_handoff);
}
device_initcall(metroid_usb_init);
