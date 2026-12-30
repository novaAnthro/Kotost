// SPDX-License-Identifier: GPL-2.0-only
/* Exercise the real power client without an RSC or a phone. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint32_t u32;
#define CMD_DB_HW_VRM 4
#define RPMH_ACTIVE_ONLY_STATE 2
#define EPROBE_DEFER 517
struct device { int dummy; };
struct tcs_cmd { u32 addr, data; };
static struct device dev;
static struct tcs_cmd logbuf[8];
static u32 base[2], mv[2], en[2], type[2];
static int writes, reads, fail_r, fail_w, wrong_mv, stuck;
static int index_of(const char *name)
{
	if (!strcmp(name, "ldob22")) return 0;
	assert(!strcmp(name, "ldod1"));
	return 1;
}
static int cmd_db_ready(void) { return -EPROBE_DEFER; }
static u32 cmd_db_read_addr(const char *name) {return base[index_of(name)];}
static u32 cmd_db_read_slave_id(const char *name) {return type[index_of(name)];}
static void msleep(int n) {assert(n == 3);}
static int rpmh_read(const struct device *d, struct tcs_cmd *c)
{
	int i = (c->addr & ~15u) == base[1];
	assert(d == &dev && (c->addr == base[i]+4 || c->addr == base[i]));
	if (++reads == fail_r) return -ETIMEDOUT;
	c->data = (c->addr == base[i]+4) ? en[i] : mv[i];
	return 0;
}
static int rpmh_write(const struct device *d, int state, const struct tcs_cmd *c, u32 n)
{
	int i = (c->addr & ~15u) == base[1];
	assert(d == &dev && state == RPMH_ACTIVE_ONLY_STATE && n == 1);
	assert(reads >= 2 && writes < 8);
	logbuf[writes++] = *c;
	if (writes == fail_w) return -ETIMEDOUT;
	if (c->addr == base[i]) mv[i] = c->data + (wrong_mv == i ? 100 : 0);
	else if (c->addr == base[i]+4) en[i] = (stuck == i ? 0 : c->data);
	else assert(c->addr == base[i]+8 && c->data == 7);
	return 0;
}
#include "metroid-power.h"
static void setup(int mask)
{
	power_dev = &dev;
	base[0] = 0x40120; base[1] = 0x40670;
	type[0] = type[1] = CMD_DB_HW_VRM;
	mv[0] = 3300; mv[1] = 1800;
	en[0] = mask & 1; en[1] = mask >> 1;
	reads = writes = fail_r = fail_w = 0;
	wrong_mv = stuck = -1;
}
static void expect(int k, u32 addr, u32 val)
{
	assert(k < writes && logbuf[k].addr == addr && logbuf[k].data == val);
}
int main(void)
{
	for (int mask = 0; mask < 4; mask++) {
		char note[48];
		int k = 0;
		setup(mask);
		assert(!panel_power());
		snprintf(note, sizeof(note), "VDD 3300  IO 1800 mV  initial %d", mask);
		assert(!strcmp(power_note, note));
		for (int i = 0; i < 2; ++i) {
			if ((mask >> i) & 1) continue;
			expect(k++, base[i], i ? 1800 : 3300);
			expect(k++, base[i]+8, 7);
			expect(k++, base[i]+4, 1);
		}
		assert(writes == k);
	}
	setup(0); power_dev = NULL;
	assert(panel_power() == -EPROBE_DEFER && !reads && !writes);
	for (int i = 0; i < 2; ++i) {
		setup(0); type[i] = 3;
		assert(panel_power() == -ENODEV && !reads && !writes);
		setup(0); base[i] += 4;
		assert(panel_power() == -ENODEV && !reads && !writes);
		setup(0); base[i] = 0;
		assert(panel_power() == -ENODEV && !reads && !writes);
		setup(1<<i); mv[i] += 8;
		assert(panel_power() == -ERANGE && !writes);
		setup(3); mv[i] -= 7;
		assert(!panel_power() && !writes);
	}
	setup(0); base[1] = base[0];
	assert(panel_power() == -ENODEV && !reads && !writes);
	for (int k = 1; k <= 6; ++k) {
		setup(0); fail_r = k;
		assert(panel_power() == -ETIMEDOUT && reads == k && writes == ((k-1)/2)*3);
		setup(0); fail_w = k;
		assert(panel_power() == -ETIMEDOUT && writes == k);
	}
	setup(0); wrong_mv = 1;
	assert(panel_power() == -ERANGE && writes == 8);
	expect(6, base[1]+4, 0); expect(7, base[0]+4, 0);
	setup(1); stuck = 1;
	assert(panel_power() == -EIO && writes == 4 && en[0]);
	expect(3, base[1]+4, 0);
	setup(2); wrong_mv = 0;
	assert(panel_power() == -ERANGE && writes == 3 && en[1]);
	setup(0); wrong_mv = 1; fail_w = 7;
	assert(panel_power() == -ERANGE && writes == 7 && en[0] && strstr(power_note, "undo!"));
	puts("PASS RPMh fake VRM: all initial states, order, guard checks, timeouts, readback and withdrawal");
}
