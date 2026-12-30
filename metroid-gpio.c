// SPDX-License-Identifier: GPL-2.0-only
/* Temporary, exclusive six-line TLMM provider for the Metroid SPI panel.
 * Do not bind together with pinctrl-msm. No PMIC, clock or IRQ writes.
 */
#include <linux/gpio/driver.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/platform_device.h>

enum { MISO, MOSI, CLK, CS, INT_N, RST_N, NPINS };
int metroid_gpio_blocked;
unsigned int metroid_gpio_config;
static const int pin_number[NPINS] = { 16, 17, 18, 19, 176, 189 };
struct mtpins {
	struct gpio_chip gc;
	void __iomem *pin[NPINS];
	u32 saved[NPINS], latch[NPINS];
};

static bool input_pin(unsigned int p)
{
	return p == MISO || p == INT_N;
}

/* Only the dedicated Metroid RESET_N in its observed Silicium state.
 * Qualcomm pinctrl-msm selects local GPIO by setting bit 12 when
 * EGPIO_PRESENT (11) is set. Never switch an arbitrary EGPIO line.
 */
static bool reset_handoff(unsigned int p, u32 v)
{
	return p == RST_N && v == 0x00000801;
}

static bool available(unsigned int p, u32 v)
{
	if ((v & BIT(11)) && !(v & BIT(12)))
		return reset_handoff(p, v);
	return v != ~0U && ((v >> 2) & 15) <= (p <= CS ? 1 : 0);
}

static int blocked(unsigned int p, u32 v)
{
	WRITE_ONCE(metroid_gpio_config, v);
	WRITE_ONCE(metroid_gpio_blocked, pin_number[p]);
	return -EBUSY;
}

static int pin_get(struct gpio_chip *gc, unsigned int p)
{
	struct mtpins *t = gpiochip_get_data(gc);

	return !!(readl(t->pin[p] + 4) & BIT(0));
}

static int pin_set(struct gpio_chip *gc, unsigned int p, int value)
{
	struct mtpins *t = gpiochip_get_data(gc);

	if (input_pin(p))
		return -EINVAL;
	writel(value ? BIT(1) : 0, t->pin[p] + 4);
	return 0;
}

static int pin_direction(struct gpio_chip *gc, unsigned int p)
{
	struct mtpins *t = gpiochip_get_data(gc);

	return (readl(t->pin[p]) & BIT(9)) ? GPIO_LINE_DIRECTION_OUT :
						 GPIO_LINE_DIRECTION_IN;
}

static int pin_mux(struct gpio_chip *gc, unsigned int p, bool output)
{
	struct mtpins *t = gpiochip_get_data(gc);
	u32 v = readl(t->pin[p]);
	u32 check = BIT(9) | GENMASK(5, 2), actual;

	if (!available(p, v))
		return blocked(p, v);
	if (reset_handoff(p, v)) {
		if (!output || v != t->saved[p])
			return blocked(p, v);
		v |= BIT(12);
		check |= BIT(12);
	}

	/* function 0, drive 6mA on SPI, 8mA and pull-up for IRQ and reset */
	v &= ~GENMASK(9, 0);
	v |= p >= INT_N ? (3 << 6) | 3 : (2 << 6);
	if (output)
		v |= BIT(9);
	writel(v, t->pin[p]);
	actual = readl(t->pin[p]);
	if ((actual ^ v) & check) {
		writel(t->saved[p], t->pin[p]);
		return blocked(p, actual);
	}
	return 0;
}

static int pin_in(struct gpio_chip *gc, unsigned int p)
{
	return input_pin(p) ? pin_mux(gc, p, false) : -EINVAL;
}

static int pin_out(struct gpio_chip *gc, unsigned int p, int v)
{
	struct mtpins *t = gpiochip_get_data(gc);
	u32 ctl;

	if (input_pin(p))
		return -EINVAL;
	ctl = readl(t->pin[p]);
	if (!available(p, ctl) || (reset_handoff(p, ctl) && ctl != t->saved[p]))
		return blocked(p, ctl);
	pin_set(gc, p, v);
	return pin_mux(gc, p, true);
}

static void pin_free(struct gpio_chip *gc, unsigned int p)
{
	struct mtpins *t = gpiochip_get_data(gc);

	if (!input_pin(p))
		writel(t->latch[p], t->pin[p] + 4);
	writel(t->saved[p], t->pin[p]);
}

static int pins_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtpins *t;
	void __iomem *base;
	int i;

	if (!of_machine_is_compatible("nothing,metroid"))
		return -ENODEV;
	t = devm_kzalloc(dev, sizeof(*t), GFP_KERNEL);
	if (!t)
		return -ENOMEM;
	for (i = 0; i < 3; i++) {
		base = devm_platform_ioremap_resource(pdev, i);
		if (IS_ERR(base))
			return PTR_ERR(base);
		if (i)
			t->pin[CS+i] = base;
		else {
			int n;

			for (n = MISO; n <= CS; n++)
				t->pin[n] = base + n * 0x1000;
		}
	}
	for (i = 0; i < NPINS; i++) {
		u32 v = readl(t->pin[i]);

		if (!available(i, v)) {
			blocked(i, v);
			return dev_err_probe(dev, -EBUSY, "pin index %d busy (%x)\n", i, v);
		}
		t->saved[i] = v;
		t->latch[i] = readl(t->pin[i] + 4) & BIT(1);
	}
	t->gc = (struct gpio_chip) {
		.label = "metroid-touch", .parent = dev, .base = -1, .ngpio = NPINS,
		.get = pin_get, .set = pin_set, .get_direction = pin_direction,
		.direction_input = pin_in, .direction_output = pin_out, .free = pin_free,
	};
	return devm_gpiochip_add_data(dev, &t->gc, t);
}

static const struct of_device_id pins_match[] = {
	{ .compatible = "nothing,metroid-touch-gpio" }, {}
};
static struct platform_driver pins_driver = {
	.driver = { .name = "metroid-touch-gpio", .of_match_table = pins_match },
	.probe = pins_probe,
};
builtin_platform_driver(pins_driver);
