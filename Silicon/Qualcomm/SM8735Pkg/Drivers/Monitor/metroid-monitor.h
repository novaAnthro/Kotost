/* SPDX-License-Identifier: GPL-2.0-only */
/* Included by vol3.c. Same reset path as the key, no TSENS writes. */
#include <linux/efi.h>
#include <linux/of_address.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/thermal.h>
#include <linux/workqueue.h>
#include "tsens-sample.h"

static struct { u64 first, bytes, attr; u32 type; } efi_ranges[256];
static unsigned int nr_ranges, all_ranges;
void __init metroid_save_map(void);
void __init metroid_save_map(void)
{
	efi_memory_desc_t *md;

	if (!efi_enabled(EFI_MEMMAP) || !efi.memmap.map)
		return;
	for_each_efi_memory_desc(md) {
		all_ranges++;
		if (nr_ranges == ARRAY_SIZE(efi_ranges))
			continue;
		efi_ranges[nr_ranges].first = md->phys_addr;
		efi_ranges[nr_ranges].bytes = md->num_pages << EFI_PAGE_SHIFT;
		efi_ranges[nr_ranges].attr = md->attribute;
		efi_ranges[nr_ranges++].type = md->type;
	}
}

static int map_show(struct seq_file *m, void *arg)
{
	unsigned int i;

	seq_printf(m, "EFI descriptors %u of %u (base size type attributes)\n", nr_ranges, all_ranges);
	for (i = 0; i < nr_ranges; i++)
		seq_printf(m, "%llx %llx %u %llx\n", efi_ranges[i].first, efi_ranges[i].bytes,
			   efi_ranges[i].type, efi_ranges[i].attr);
	return 0;
}

static void __iomem *tm_base;
static bool mon_sim;
static unsigned long mon_start, last_complete;
static DEFINE_SPINLOCK(mon_lock);
static struct mon_pair sample_pair;
static unsigned int scans, misses, left_ms;
static int peak_mc = -50000;

static struct mon_pair read_pair(void)
{
	unsigned int v[2] = {};

	if (mon_sim)
		return mon_decode(BIT(21)|351, BIT(21)|362);
	if (tm_base) {
		for (int i = 0; i < 2; i++) {
			for (int n = 0; n < 3; n++) {
				v[i] = readl(tm_base + 0xa0 + 4 * (9 + i));
				if (v[i] & BIT(21)) break;
			}
		}
	}
	return mon_decode(v[0],v[1]);
}

static int monitor_temp(struct thermal_zone_device *tz, int *mc)
{
	unsigned long flags;
	struct mon_pair s;

	spin_lock_irqsave(&mon_lock, flags);
	s = sample_pair;
	spin_unlock_irqrestore(&mon_lock, flags);
	if (!s.valid) return -EAGAIN;
	*mc = s.high;
	return 0;
}
static const struct thermal_zone_device_ops mon_ops = { .get_temp = monitor_temp };

static int mon_show(struct seq_file *m, void *arg)
{
	unsigned long flags;
	struct mon_pair s;
	unsigned int num, bad, left;
	int peak;

	spin_lock_irqsave(&mon_lock, flags);
	s = sample_pair;
	num = scans;
	bad = misses;
	left = left_ms;
	peak = peak_mc;
	spin_unlock_irqrestore(&mon_lock, flags);
	if (s.valid)
		seq_printf(m,"TSENS1 %s max %d mC  mask %u  reset %u ms\n",
			   mon_sim ? "SIM" : "CPU", s.high, s.valid, left);
	else
		seq_printf(m,"TSENS1 NO DATA  reset %u ms\n", left);
	for (int i=0; i<2; i++) {
		seq_printf(m,"channel %d ",9+i);
		if (s.valid & BIT(i)) seq_printf(m,"%d mC\n",s.mc[i]);
		else seq_puts(m,"unavailable\n");
	}
	seq_printf(m,"samples %u incomplete %u peak_mC ", num, bad);
	if (peak == -50000) seq_puts(m,"NA");
	else seq_printf(m,"%d",peak);
	seq_printf(m," limit_mC %u\n", MON_LIMIT);
	return 0;
}

static void mon_tick(struct timer_list *t)
{
	struct mon_pair s = read_pair();
	unsigned long now = jiffies, flags;
	unsigned int age = jiffies_to_msecs(now - mon_start);
	unsigned int stale, left;
	enum mon_decision action;

	if (s.valid == 3) last_complete = now;
	stale = jiffies_to_msecs(now - last_complete);
	action = mon_check(s,age,stale);
	left = MON_MS - min(age,(unsigned int)MON_MS);
	if (s.valid != 3)
		left = min(left, MON_LOST_MS - min(stale,(unsigned int)MON_LOST_MS));
	spin_lock_irqsave(&mon_lock, flags);
	sample_pair = s;
	if (s.valid && s.high > peak_mc) peak_mc = s.high;
	scans++;
	misses += s.valid != 3;
	left_ms = left;
	spin_unlock_irqrestore(&mon_lock, flags);
	if (action != MON_OK && !mon_sim) {
		pr_emerg("Metroid monitor reset reason %d valid %u high %d\n", action, s.valid, s.high);
		vol3_reset();
	}
	mod_timer(t, jiffies + msecs_to_jiffies(200));
}
static struct timer_list mon_timer;

static int __init monitor_init(void)
{
	struct device_node *node;
	struct resource r;
	struct thermal_zone_device *tz;

	mon_sim = of_machine_is_compatible("linux,dummy-virt") &&
		of_property_read_bool(of_root, "metroid,simulate-tsens");
	if (!mon_sim && !of_machine_is_compatible("nothing,metroid")) return 0;
	proc_create_single("metroid_map",0400,NULL,map_show);
	if (!mon_sim) {
		node = of_find_compatible_node(NULL,NULL,"nothing,metroid-tsens-monitor");
		if (node && !of_address_to_resource(node,0,&r) &&
		    r.start == 0xc229000 && resource_size(&r) == 0x1ff &&
		    request_mem_region(r.start,resource_size(&r),"metroid-tsens"))
			tm_base = ioremap(r.start,resource_size(&r));
		of_node_put(node);
		if (!rate) rate = read_sysreg(cntfrq_el0);
	}
	mon_start = last_complete = jiffies;
	timer_setup(&mon_timer,mon_tick,0);
	mon_tick(&mon_timer);
	proc_create_single("metroid_temp",0444,NULL,mon_show);
	tz = thermal_tripless_zone_device_register("metroid-cpu",NULL,&mon_ops,NULL);
	if (IS_ERR(tz)) pr_warn("Metroid thermal zone %ld\n",PTR_ERR(tz));
	else if (thermal_zone_device_enable(tz)) pr_warn("Metroid zone enable failed\n");
	pr_info("Metroid TSENS1 %s 9+10, 200ms\n",mon_sim ? "SIM" : "read-only");
	return 0;
}
late_initcall(monitor_init);
