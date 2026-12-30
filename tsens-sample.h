/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef METROID_TSENS_SAMPLE_H
#define METROID_TSENS_SAMPLE_H
#define MON_LIMIT 70000
#define MON_MS 20000
#define MON_LOST_MS 8000
struct mon_pair { int mc[2]; unsigned valid; int high; };
static inline int decode_tm(unsigned raw, int *mc)
{
	int code = raw & 4095;
	if (!(raw & (1u<<21)) || raw == ~0u) return 0;
	if (code >= 2048) code -= 4096;
	if (code < -400) return 0;
	*mc = code * 100;
	return 1;
}
static inline struct mon_pair mon_decode(unsigned a, unsigned b)
{
	struct mon_pair t = { .high = -50000 };
	unsigned raw[] = {a,b};
	for (int i = 0; i < 2; ++i) {
		if (!decode_tm(raw[i], &t.mc[i])) continue;
		t.valid |= 1u << i;
		if (t.mc[i] > t.high) t.high = t.mc[i];
	}
	return t;
}
enum mon_decision { MON_OK, MON_HOT, MON_TIMEOUT, MON_MISSING };
static inline enum mon_decision mon_check(struct mon_pair t, unsigned age, unsigned stale)
{
	if (t.valid && t.high >= MON_LIMIT) return MON_HOT;
	if (age >= MON_MS) return MON_TIMEOUT;
	if (t.valid != 3 && stale >= MON_LOST_MS) return MON_MISSING;
	return MON_OK;
}
#endif
