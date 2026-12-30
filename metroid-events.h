/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef METROID_EVENTS_H
#define METROID_EVENTS_H
/* One event consumer. Observe copies already delivered to the DWC3 driver.
 * Device event: bits 7:0 == 1, type in 11:8.
 * Endpoint event: bit 0 clear, physical EP in 5:1, type in 9:6.
 */
struct metroid_stats {
	u32 total, zero, invalid, first_bad, last, reset, connect, disconnect;
	u32 setup, desc, addr, cfg, submit, done, errors, bytes;
	u32 request, value, length, direction;
};

static inline void metroid_count_event(struct metroid_stats *s, u32 raw)
{
	s->last = raw;
	s->total++;
	if ((raw & 255) == 1) {
		switch ((raw >> 8) & 15) {
		case 0: s->disconnect++; break;
		case 1: s->reset++; break;
		case 2: s->connect++; break;
		}
	} else if (!(raw & 1)) {
		u32 type = (raw >> 6) & 15;
		u32 ep = (raw >> 1) & 31;

		if (!type) {
			if (!s->invalid)
				s->first_bad = raw;
			s->invalid++;
			if (!raw)
				s->zero++;
		} else if (ep <= 1 && type == 1) {
			s->done++;
		}
	}
}

static inline void metroid_count_setup(struct metroid_stats *s, u32 type,
					u32 req, u32 val, u32 len)
{
	s->setup++;
	s->request = (type << 8) | req;
	s->value = val;
	s->length = len;
	if (type == 0x80 && req == 6)
		s->desc++;
	if (type == 0 && req == 5)
		s->addr++;
	if (type == 0 && req == 9)
		s->cfg++;
}

static inline void metroid_count_start(struct metroid_stats *s, int ret)
{
	if (ret < 0)
		s->errors++;
	else
		s->submit++;
}
#endif
