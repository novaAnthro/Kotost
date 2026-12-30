/* SPDX-License-Identifier: GPL-2.0-only */
/* SM8735-only bring-up. Direct accesses cover two dedicated BCRs,
 * sleep CBCR and TCSR_USB2_CLKREF_EN. EUD is read-only.
 */
struct usb_hw {
	void __iomem *gcc, *phy_bcr, *ref, *eud;
	struct device *client;
	const char *step;
	u32 before, rep, ref_orig, sleep_orig;
};

struct usb_supply {
	const char *id;
	u32 low, high, addr;
	bool active;
};

static int supply_state(struct usb_hw *h, struct usb_supply *r)
{
	struct tcs_cmd cmd = { .addr = r->addr + 4 };
	int ret = rpmh_read(h->client, &cmd);

	if (ret)
		return ret;
	r->active = cmd.data & 1;
	if (!r->active)
		return 0;
	cmd.addr = r->addr;
	ret = rpmh_read(h->client, &cmd);
	if (ret)
		return ret;
	cmd.data &= 0x1fff;
	return cmd.data + 7 < r->low || cmd.data > r->high + 7 ? -ERANGE : 0;
}

static int usb_supplies(struct usb_hw *h)
{
	/* DT order from msm_eusb2_phy_power. Last two are observations only.
	 * Never change an enabled supply or lower another consumer's vote.
	 */
	struct usb_supply r[] = {
		{ "ldob3", 880, 950, 0, false },
		{ "ldob4", 1200, 1200, 0, false },
		{ "ldob2", 880, 925, 0, false },
		{ "ldob7", 1800, 1800, 0, false },
		{ "ldob17", 2700, 3544, 0, false },
	};
	unsigned int i, j;
	int ret;

	for (i = 0; i < ARRAY_SIZE(r); i++) {
		h->step = r[i].id;
		r[i].addr = cmd_db_read_addr(r[i].id);
		if ((r[i].addr >> 16) != CMD_DB_HW_VRM || (r[i].addr & 15) ||
		    cmd_db_read_slave_id(r[i].id) != CMD_DB_HW_VRM)
			return -ENODEV;
		for (j = 0; j < i; j++)
			if (r[i].addr == r[j].addr)
				return -EINVAL;
	}
	for (i = 0; i < ARRAY_SIZE(r); i++) {
		h->step = r[i].id;
		ret = supply_state(h, &r[i]);
		if (ret)
			return ret;
		if (r[i].active)
			h->before |= BIT(i);
	}
	h->rep = h->before >> 3;
	for (i = 0; i < 3; i++) {
		struct tcs_cmd votes[] = {
			{ .addr = r[i].addr, .data = r[i].low },
			{ .addr = r[i].addr + 8, .data = 7 },
			{ .addr = r[i].addr + 4, .data = 1 },
		};

		if (r[i].active)
			continue;
		h->step = r[i].id;
		for (j = 0; j < ARRAY_SIZE(votes); j++) {
			ret = rpmh_write(h->client, RPMH_ACTIVE_ONLY_STATE, &votes[j], 1);
			if (ret)
				return ret;
		}
		msleep(3);
		ret = supply_state(h, &r[i]);
		if (ret || !r[i].active)
			return ret ? ret : -EIO;
	}
	return 0;
}

static int usb_pulse(void __iomem *p)
{
	u32 orig = readl(p), held;

	if (orig & BIT(0))
		return -EBUSY;
	writel(orig | BIT(0), p);
	held = readl(p);
	usleep_range(100, 150);
	writel(orig, p);
	if ((readl(p) & BIT(0)) || !(held & BIT(0)))
		return -EIO;
	usleep_range(100, 150);
	return 0;
}

static int prepare_usb(struct usb_hw *h)
{
	static const u8 cbcr[] = { 0x18, 0x2c, 0x90, 0x94 };
	static const char * const names[] = { "master", "utmi", "iface", "bus" };
	u32 reg;
	unsigned int i;
	int ret;

	h->step = "GDSC";
	reg = readl(h->gcc + 4);
	if (!(reg & BIT(31)) || (reg & BIT(0)))
		return -EHOSTDOWN;
	for (i = 0; i < ARRAY_SIZE(cbcr); ++i) {
		h->step = names[i];
		reg = readl(h->gcc + cbcr[i]);
		if ((reg & BIT(31)) || !(reg & BIT(0)))
			return -EHOSTDOWN;
	}
	h->step = "EUD active";
	if (readl(h->eud) & BIT(0))
		return -EBUSY;
	h->step = "BCR busy";
	if ((readl(h->gcc) | readl(h->phy_bcr)) & BIT(0))
		return -EBUSY;
	h->step = "clock read";
	h->ref_orig = readl(h->ref);
	h->sleep_orig = readl(h->gcc + 0x28);
	if (h->ref_orig == ~0U || h->sleep_orig == ~0U)
		return -EIO;
	ret = usb_supplies(h);
	if (ret)
		return ret;
	h->step = "sleep clk";
	if (!(h->sleep_orig & BIT(0)))
		writel(h->sleep_orig | BIT(0), h->gcc + 0x28);
	for (i = 0; i < 100; ++i) {
		reg = readl(h->gcc + 0x28);
		if ((reg & (BIT(0) | BIT(31))) == BIT(0))
			break;
		udelay(2);
	}
	if (i == 100)
		return -ETIMEDOUT;
	h->step = "ref clk";
	if (!(h->ref_orig & BIT(0)))
		writel(h->ref_orig | BIT(0), h->ref);
	if (!(readl(h->ref) & BIT(0)))
		return -EIO;
	usleep_range(100, 150);
	h->step = "USB30 BCR";
	ret = usb_pulse(h->gcc);
	if (ret)
		return ret;
	h->step = "PHY BCR";
	return usb_pulse(h->phy_bcr);
}
