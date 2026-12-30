/* SPDX-License-Identifier: GPL-2.0-only */
/* Temporary APPS RSC client for a single, built-in, RAM-only panel.
 * No sleep/wake votes. No direct SPMI or PMIC MMIO writes.
 * VRM register offsets and PMIC5 LDO HPM follow qcom-rpmh-regulator.c.
 */
static struct device *power_dev;
static char power_note[48] = "RPMh waiting";
struct rail {
	const char *name;
	u32 mv, base, enabled, actual;
	bool voted, checked;
};

static int read_rail(struct rail *r)
{
	struct tcs_cmd cmd = { .addr = r->base + 4 };
	int err = rpmh_read(power_dev, &cmd);

	if (err)
		return err;
	r->enabled = cmd.data & 1;
	r->actual = 0;
	if (!r->enabled) {
		r->checked = true;
		return 0;
	}
	cmd.addr = r->base;
	err = rpmh_read(power_dev, &cmd);
	if (err)
		return err;
	r->actual = cmd.data & 0x1fff;
	r->checked = true;
	/* Accept 8 mV selector rounding, never change a live rail. */
	if (r->actual + 7 < r->mv || r->actual > r->mv + 7)
		return -ERANGE;
	return 0;
}

static int request_rail(struct rail *r)
{
	struct tcs_cmd cmd = { .addr = r->base, .data = r->mv };
	int err;

	if (r->enabled)
		return 0;
	err = rpmh_write(power_dev, RPMH_ACTIVE_ONLY_STATE, &cmd, 1);
	if (err)
		return err;
	cmd.addr = r->base + 8;
	cmd.data = 7; /* PMIC5 LDO high power mode */
	err = rpmh_write(power_dev, RPMH_ACTIVE_ONLY_STATE, &cmd, 1);
	if (err)
		return err;
	cmd.addr = r->base + 4;
	cmd.data = 1;
	err = rpmh_write(power_dev, RPMH_ACTIVE_ONLY_STATE, &cmd, 1);
	if (err)
		return err;
	r->voted = true;
	r->checked = false;
	msleep(3);
	err = read_rail(r);
	return err ? err : (r->enabled ? 0 : -EIO);
}

static int panel_power(void)
{
	struct rail rails[] = { { .name = "ldob22", .mv = 3300 },
				{ .name = "ldod1", .mv = 1800 } };
	unsigned int i, before = 0, j;
	const char *step = "read";
	int err;

	if (!power_dev) {
		snprintf(power_note, sizeof(power_note), "No RSC, cmd-db %d", cmd_db_ready());
		return -EPROBE_DEFER;
	}
	for (i = 0; i < 2; ++i) {
		struct rail *r = &rails[i];

		r->base = cmd_db_read_addr(r->name);
		if ((r->base >> 16) != CMD_DB_HW_VRM || (r->base & 15) ||
		    cmd_db_read_slave_id(r->name) != CMD_DB_HW_VRM ||
		    (i && r->base == rails[0].base)) {
			snprintf(power_note, sizeof(power_note), "Invalid VRM %s", r->name);
			return -ENODEV;
		}
	}
	for (i = 0; i < 2; ++i) {
		err = read_rail(&rails[i]);
		if (err)
			goto fail;
		before |= rails[i].enabled << i;
	}
	step = "vote";
	for (i = 0; i < 2; ++i) {
		err = request_rail(&rails[i]);
		if (err)
			goto fail;
	}
	snprintf(power_note, sizeof(power_note), "VDD %u  IO %u mV  initial %u",
		 rails[0].actual, rails[1].actual, before);
	return 0;
fail:
	/* Only withdraw acknowledged new enables on a confirmed bad
	 * readback. A transport error leaves the remote state unknown.
	 * Never send another command after timeout or cut VDD under IO.
	 */
	if (rails[i].checked && rails[i].voted && !(before & 2)) {
		for (j = i + 1; j; --j) {
			struct rail *r = &rails[j - 1];
			struct tcs_cmd off = { .addr = r->base + 4 };

			if (r->voted && rpmh_write(power_dev, RPMH_ACTIVE_ONLY_STATE, &off, 1)) {
				step = "undo!";
				break;
			}
		}
	}
	snprintf(power_note, sizeof(power_note), "%s %s err %d %u mV",
		 rails[i].name, step, err, rails[i].actual);
	return err;
}
