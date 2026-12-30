/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef METROID_VOL3_H
#define METROID_VOL3_H
/* Monotonic counter ticks. A held key on entry never counts. */
struct vol3_state {
	unsigned long long changed, first, pressed, last;
	unsigned int clicks;
	int seen, raw, stable, released;
};

static inline int vol3_sample(struct vol3_state *s, int key,
			      unsigned long long now, unsigned int hz)
{
	if (key < 0 || !hz) {
		*s = (struct vol3_state){0};
		return 0;
	}
	if (s->seen && now - s->last > hz / 5)
		*s = (struct vol3_state){0};
	s->last = now;
	if (s->clicks && now - s->first > 2ULL * hz)
		s->clicks = 0;
	if (!s->seen || key != s->raw) {
		s->seen = 1;
		s->raw = key;
		s->changed = now;
		return 0;
	}
	if (now - s->changed < hz / 40)
		return 0;
	if (!s->released) {
		if (!key)
			s->released = 1;
		return 0;
	}
	if (key == s->stable)
		return 0;
	s->stable = key;
	if (key) {
		s->pressed = now;
		if (!s->clicks)
			s->first = now;
		return 0;
	}
	if (now - s->pressed > hz * 3ULL / 4 || now - s->first > 2ULL * hz) {
		s->clicks = 0;
		return 0;
	}
	if (++s->clicks < 3)
		return 0;
	*s = (struct vol3_state){0};
	return 1;
}
#endif
