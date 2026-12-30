/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FT_FRAME_H
#define FT_FRAME_H
#define CONTACTS 10
#define FRAME 84
#define PANEL_X 1260
#define PANEL_Y 2800
struct ft_point { unsigned short x, y; };
struct ft_frame { unsigned int mask; struct ft_point p[CONTACTS]; };

static inline unsigned short ft_crc(const unsigned char *p, unsigned int len)
{
	unsigned int c = 0xffff, i;

	while (len--) {
		c ^= *p++;
		for (i = 0; i < 8; i++)
			c = (c >> 1) ^ ((c & 1) ? 0x8408 : 0);
	}
	return c;
}

static inline int ft_check(const unsigned char *rx, unsigned int n)
{
	if (!n || n > FRAME || (rx[3] & 0xa0))
		return -1;
	return ft_crc(rx + 7, n) == (rx[n + 7] | (rx[n + 8] << 8)) ? 0 : -2;
}

enum { FT_INIT = 1, FT_TYPE = -2, FT_COUNT = -3, FT_ID = -4, FT_XY = -5 };
/* Both native and high-resolution formats carry integer X/Y in the
 * same four bytes. Ignore sub-pixel fractions for the 1260 x 2800 grid.
 */
static inline int ft_decode(const unsigned char *b, unsigned int len, struct ft_frame *f)
{
	unsigned int type, count, stride, base, i, seen = 0, down = 0;

	f->mask = 0;
	if (len != FRAME)
		return -1;
	type = b[1] >> 4;
	count = b[1] & 15;
	/* FocalTech fts_read_parse_touchdata: FW initialized, release slots. */
	if (b[1] == 255 && b[2] == 255 && b[3] == 255 && b[4] == 255)
		return FT_INIT;
	if (type != 0 && type != 2)
		return FT_TYPE;
	if (count > CONTACTS || (type == 2 && !count))
		return FT_COUNT;
	if (!count)
		return 0;
	stride = type ? 8 : 6;
	base = type ? 4 : 2;
	for (i = 0; i < (type ? count : CONTACTS); i++) {
		const unsigned char *p = b + base + i * stride;
		unsigned int id = p[2] >> 4, flag = p[0] >> 6;
		unsigned int x, y;

		if (!type && id == 15)
			break;
		if (id >= CONTACTS || (seen & (1U << id)) || flag == 3)
			return FT_ID;
		seen |= 1U << id;
		if (flag == 1)
			continue;
		x = ((p[0] & 15) << 8) | p[1];
		y = ((p[2] & 15) << 8) | p[3];
		if (x > PANEL_X || y > PANEL_Y)
			return FT_XY;
		f->p[id].x = x == PANEL_X ? x - 1 : x;
		f->p[id].y = y == PANEL_Y ? y - 1 : y;
		f->mask |= 1U << id;
		down++;
		if (!type && down == count)
			break;
	}
	return type || down == count ? 0 : FT_COUNT;
}
#endif
