// SPDX-License-Identifier: GPL-2.0-only
/* QEMU-only SPI peripheral on GPIO lines. Exercises the real spi-gpio host. */
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/gpio/driver.h>
#include "ft-frame.h"

enum { MISO, MOSI, CLK, CS, INT_N, RST_N, NPINS };
struct simulator {
	struct gpio_chip gc;
	unsigned int step, bits;
	u8 line[NPINS], tx[FRAME+9], rx[FRAME+9];
	bool reset_seen;
};

static int sim_response(struct simulator *s)
{
	const u8 *tx = s->tx;
	u8 *rx = s->rx, *b;
	unsigned int *step = &s->step;
	unsigned int n, phase, crc;

	if (tx[1] != 0xa0 || tx[2] != 0)
		return -EINVAL;
	n = tx[3];
	if (n > FRAME)
		return -EINVAL;
	memset(rx, 0, sizeof(s->rx));
	b = rx + 7;
	if (n == 1 && (tx[0] == 0xa3 || tx[0] == 0x9f))
		b[0] = tx[0] == 0xa3 ? 0x56 : 0x72;
	else if (tx[0] == 1 && n == FRAME) {
		phase = (*step)++ % 300;
		if (phase < 4) {
			memset(b + 1, 0xff, 4);
		} else if (phase < 170) {
			b[1] = 0x22;
			b[4] = 0x81; b[5] = 0x3b; b[6] = 0x02; b[7] = 0xbc;
			b[12] = 0x83; b[13] = 0xb1; b[14] = 0x38; b[15] = 0x34;
		} else if (phase < 210) {
			b[1] = 1;
			b[2] = 0x82; b[3] = 0x76; b[4] = 0x05; b[5] = 0x78;
		} else if (phase >= 230 && phase < 280) {
			b[1] = 1;
			b[2] = 0x82; b[3] = 0x76; b[4] = 0x09; b[5] = 0xc4;
		}
	} else {
		return -EINVAL;
	}
	crc = ft_crc(b, n);
	b[n] = crc;
	b[n+1] = crc >> 8;
	if (n == FRAME && *step % 300 == 9)
		b[n] ^= 1;
	return 0;
}

static int sim_get(struct gpio_chip *gc, unsigned int p)
{
	struct simulator *s = gpiochip_get_data(gc);

	return s->line[p];
}

static int sim_set(struct gpio_chip *gc, unsigned int p, int v)
{
	struct simulator *s = gpiochip_get_data(gc);
	unsigned int byte = s->bits / 8, bit = 7 - s->bits % 8;

	if (p == MISO || p == INT_N)
		return -EINVAL;
	if (p == RST_N && !v)
		s->reset_seen = true;
	if (p == CS && !v) {
		memset(s->tx, 0, sizeof(s->tx));
		memset(s->rx, 0, sizeof(s->rx));
		s->bits = 0;
	}
	if (p == CLK && v && !s->line[CLK] && !s->line[CS] &&
	    s->reset_seen && s->line[RST_N] && byte < sizeof(s->tx)) {
		s->tx[byte] |= s->line[MOSI] << bit;
		s->line[MISO] = (s->rx[byte] >> bit) & 1;
		if (++s->bits == 32 && sim_response(s))
			memset(s->rx, 0xff, sizeof(s->rx));
	}
	s->line[p] = !!v;
	return 0;
}

static int sim_in(struct gpio_chip *gc, unsigned int p)
{
	return p == MISO || p == INT_N ? 0 : -EINVAL;
}

static int sim_probe(struct platform_device *pd)
{
	struct simulator *s;

	if (!of_machine_is_compatible("linux,dummy-virt"))
		return -ENODEV;
	s = devm_kzalloc(&pd->dev, sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	s->line[CS] = 1;
	s->gc = (struct gpio_chip) {
		.label = "qemu-touch", .parent = &pd->dev, .base = -1, .ngpio = NPINS,
		.get = sim_get, .set = sim_set,
		.direction_input = sim_in, .direction_output = sim_set,
	};
	return devm_gpiochip_add_data(&pd->dev, &s->gc, s);
}

static const struct of_device_id sim_match[] = { { .compatible = "metroid,test-gpio" }, {} };
static struct platform_driver sim_driver = {
	.driver = { .name = "metroid-sim", .of_match_table = sim_match },
	.probe = sim_probe,
};
builtin_platform_driver(sim_driver);
