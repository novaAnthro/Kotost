// SPDX-License-Identifier: GPL-2.0-only
/* Standalone Metroid diagnostic kernel, single CPU, no Linux SPMI master. */
#include <linux/arm-smccc.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/timer.h>
#include <asm/fixmap.h>
#include <asm/sysreg.h>
#include <uapi/linux/psci.h>
#include "vol3.h"

void __init metroid_vol3_init(void);
void metroid_vol3_panic(void);

static void __iomem *observer;
static unsigned int rate;
static struct vol3_state normal;
static struct timer_list timer;
static bool emergency;

/* PMK8550 SID=0, PON_HLOS 0x1300, RT_STS 0x10, GEN3 RESIN_N bit 6.
 * Only submit EXT_READL through EE0's observer. No PMIC writes.
 */
static int read_resin(void)
{
	unsigned int i;
	u32 status;

	writel((1U << 27) | (0x10 << 4), observer);
	for (i = 0; i < 1000; i++) {
		status = readl(observer + 8);
		if (status & 0x0e)
			return -EIO;
		if (status & 1)
			return !!(readl(observer + 0x18) & BIT(6));
		cpu_relax();
	}
	return -ETIMEDOUT;
}

static u64 ticks(void)
{
	isb();
	return read_sysreg(cntvct_el0);
}

static void wait_ms(unsigned int ms)
{
	u64 start = ticks(), delta = (u64)rate * ms / 1000;

	while (ticks() - start < delta)
		cpu_relax();
}

#define GH_WDT(n) ARM_SMCCC_CALL_VAL(ARM_SMCCC_FAST_CALL, ARM_SMCCC_SMC_32, \
				     ARM_SMCCC_OWNER_VENDOR_HYP, (n))

/* NothingOSS gh_virt_wdt.c ABI. Guest virtual WDT, times in ms. */
static void vol3_reset(void)
{
	struct arm_smccc_res r;
	unsigned long flags;
	bool enabled;

	local_irq_save(flags);
	arm_smccc_1_1_smc(GH_WDT(6), 0, &r);
	if ((int)r.a0)
		goto psci;
	enabled = r.a1 & 1;
	arm_smccc_1_1_smc(GH_WDT(8), 500, 1000, &r);
	if ((int)r.a0)
		goto psci;
	if (!enabled) {
		arm_smccc_1_1_smc(GH_WDT(5), 3, &r);
		if ((int)r.a0)
			goto psci;
	}
	arm_smccc_1_1_smc(GH_WDT(7), 0, &r);
	/* Do not pet it again. Allow time for bite even if the pet failed. */
	wait_ms(1600);
psci:
	arm_smccc_1_1_smc(PSCI_0_2_FN_SYSTEM_RESET, 0, 0, 0, &r);
	local_irq_restore(flags);
}

static bool poll_key(struct vol3_state *state)
{
	int value = read_resin();

	if (vol3_sample(state, value, ticks(), rate))
		vol3_reset();
	return value >= 0;
}

static void vol3_timer(struct timer_list *unused)
{
	if (READ_ONCE(emergency))
		return;
	if (!poll_key(&normal)) {
		pr_warn("VOL3: SPMI read failed, stopping normal polling\n");
		return;
	}
	mod_timer(&timer, jiffies + msecs_to_jiffies(10));
}

static int __init vol3_start(void)
{
	if (observer) {
		timer_setup(&timer, vol3_timer, 0);
		mod_timer(&timer, jiffies + 1);
	}
	return 0;
}
late_initcall(vol3_start);

/* Called after console flush, before reenabling interrupts. No sleeping,
 * slab, jiffies, locks, input subsystem or generic watchdog required.
 */
void metroid_vol3_panic(void)
{
	struct vol3_state state = {0};

	if (!observer)
		return;
	WRITE_ONCE(emergency, true);
	for (;;) {
		bool ok = poll_key(&state);

		wait_ms(ok ? 10 : 100);
	}
}

#define MMIO(slot) ((void __iomem *)fix_to_virt(slot))

void __init metroid_vol3_init(void)
{
	void __iomem *core, *map, *cnfg;
	unsigned int i, count, offset;
	int apid = -1;

	struct device_node *node;

	if (!of_machine_is_compatible("nothing,metroid"))
		return;
	node = of_find_compatible_node(NULL, NULL, "nothing,metroid-vol3");
	if (!node)
		return;
	of_node_put(node);
	BUILD_BUG_ON(PAGE_SIZE != 4096);
	BUILD_BUG_ON(IS_ENABLED(CONFIG_SPMI));
	rate = read_sysreg(cntfrq_el0);
	if (!rate)
		return;
	/* Primary SPMI bus, arbiter v7. All addresses from Metroid FDT. */
	set_fixmap_io(FIX_VOL_CORE, 0x0c400000);
	core = MMIO(FIX_VOL_CORE);
	if (readl(core) >> 28 != 7)
		goto failed;
	count = readl(core + 4) & 0x7ff;
	if (!count || count > 1024)
		goto failed;
	set_fixmap_io(FIX_VOL_APID, 0x0c402000);
	set_fixmap_io(FIX_VOL_CNFG, 0x0c42d000);
	map = MMIO(FIX_VOL_APID);
	cnfg = MMIO(FIX_VOL_CNFG);
	for (i = 0; i < count; i++) {
		if (((readl(map + i * 4) >> 8) & 0xfff) != 0x13)
			continue;
		if (apid < 0 || !(readl(cnfg + i * 4) & 7))
			apid = i;
	}
	if (apid < 0)
		goto failed;
	offset = apid * 0x20;
	set_fixmap_io(FIX_VOL_OBS, 0x0c440000 + (offset & PAGE_MASK));
	observer = MMIO(FIX_VOL_OBS) + (offset & (PAGE_SIZE - 1));
	if (read_resin() < 0) {
		observer = NULL;
		goto failed;
	}
	pr_info("VOL3: RESIN APID %d ready, 3 clicks in 2s\n", apid);
	return;
failed:
	pr_warn("VOL3: PMIC observer unavailable, gesture disabled\n");
}

#include "metroid-monitor.h"
