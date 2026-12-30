// SPDX-License-Identifier: GPL-2.0-only
/* Metroid RAM boot prototype: FT3683G SPI v2 reads only. */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/input/mt.h>
#include <linux/of.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/spi/spi.h>
#include <linux/platform_device.h>
#include <soc/qcom/cmd-db.h>
#include <soc/qcom/rpmh.h>
#include "metroid-power.h"
#include "ft-frame.h"

static int supply_probe(struct platform_device *pd)
{
	if (!of_machine_is_compatible("nothing,metroid") ||
	    !of_device_is_compatible(pd->dev.parent->of_node, "qcom,rpmh-rsc") ||
	    !dev_get_drvdata(pd->dev.parent))
		return -ENODEV;
	power_dev = &pd->dev;
	return 0;
}

static const struct of_device_id supply_ids[] = {
	{ .compatible = "nothing,metroid-touch-power" }, {}
};
static struct platform_driver supply_driver = {
	.driver = { .name = "metroid-power", .of_match_table = supply_ids,
		    .suppress_bind_attrs = true },
	.probe = supply_probe,
};

struct ft {
	struct spi_device *spi;
	unsigned int failures;
	struct gpio_desc *irq;
	u8 tx[FRAME + 9], rx[FRAME + 9];
};

/* Single panel. No lifetime-dependent pointers in procfs. */
static const char *stage = "Waiting for GPIO / SPI";
static unsigned int good, bad, ident, sample;
static bool simulation;
static char id_note[48];
extern int metroid_gpio_blocked;
extern unsigned int metroid_gpio_config;

static int status_show(struct seq_file *m, void *v)
{
	int pin = READ_ONCE(metroid_gpio_blocked);

	if (pin) {
		seq_printf(m, "GPIO %d busy, ctl %08x\nNo SPI transfer\n", pin,
			   READ_ONCE(metroid_gpio_config));
		return 0;
	}
	seq_printf(m, "%s\nID %04x  OK %u  ERR %u  %s\n", READ_ONCE(stage),
		   READ_ONCE(ident), READ_ONCE(good), READ_ONCE(bad),
		   simulation ? "SIM" : "SPI");
	if (!simulation) {
		seq_printf(m, "%s\n", power_note);
		if (id_note[0])
			seq_printf(m, "%s\n", id_note);
	}
	return 0;
}

static int ft_read(struct ft *ft, u8 reg, unsigned int n)
{
	struct spi_transfer tr = {
		.tx_buf = ft->tx, .rx_buf = ft->rx, .len = n + 9,
	};
	int ret;

	if (!n || n > FRAME)
		return -EINVAL;
	ft->tx[0] = reg;
	ft->tx[1] = 0xa0;
	ft->tx[2] = 0;
	ft->tx[3] = n;
	ret = spi_sync_transfer(ft->spi, &tr, 1);
	usleep_range(160, 230);
	if (ret)
		return ret;
	WRITE_ONCE(sample, ft->rx[7]);
	ret = ft_check(ft->rx, n);
	return ret == -2 ? -EBADMSG : ret ? -EPROTO : 0;
}

static DEFINE_MUTEX(diag_lock);
static struct {
	unsigned int init, spi, crc, proto, type, count, id, xy;
	unsigned int valid, contact_frames, peak, init_run, longest_init;
	int irq, bad_irq, reason;
	u8 head[12];
} diag;

static int debug_show(struct seq_file *m, void *v)
{
	mutex_lock(&diag_lock);
	seq_printf(m, "VALID %u CONTACT_FRAMES %u PEAK %u INIT_RUN %u INIT_MAX %u\n",
		   diag.valid, diag.contact_frames, diag.peak, diag.init_run, diag.longest_init);
	seq_printf(m, "INT %d FW_INIT %u SPI %u CRC %u PROTO %u TYPE %u COUNT %u ID %u XY %u\n",
		   diag.irq, diag.init, diag.spi, diag.crc, diag.proto, diag.type,
		   diag.count, diag.id, diag.xy);
	seq_printf(m, "LAST_ERR %d INT %d HEADER %12phN\n",
		   diag.reason, diag.bad_irq, diag.head);
	mutex_unlock(&diag_lock);
	return 0;
}

static void ft_poll(struct input_dev *in)
{
	struct ft *ft = input_get_drvdata(in);
	struct ft_frame f = {};
	int irq = gpiod_get_value_cansleep(ft->irq);
	int i, err = ft_read(ft, 1, FRAME);
	int frame = err ? 0 : ft_decode(ft->rx + 7, FRAME, &f);

	mutex_lock(&diag_lock);
	diag.irq = irq;
	if (err || frame != FT_INIT)
		diag.init_run = 0;
	if (err || frame < 0) {
		diag.reason = err ?: frame;
		diag.bad_irq = irq;
		if (err && err != -EBADMSG && err != -EPROTO)
			memset(diag.head, 0, sizeof(diag.head));
		else
			memcpy(diag.head, ft->rx + 7, sizeof(diag.head));
		if (err == -EBADMSG) diag.crc++;
		else if (err == -EPROTO) diag.proto++;
		else if (err) diag.spi++;
		else if (frame == FT_TYPE) diag.type++;
		else if (frame == FT_COUNT) diag.count++;
		else if (frame == FT_ID) diag.id++;
		else diag.xy++;
	} else if (frame == FT_INIT) {
		diag.init++;
		diag.init_run++;
		diag.longest_init = max(diag.longest_init, diag.init_run);
	} else {
		diag.valid++;
		if (f.mask) {
			diag.contact_frames++;
			diag.peak = max_t(unsigned int, diag.peak, hweight32(f.mask));
		}
	}
	mutex_unlock(&diag_lock);
	if (err || frame < 0) {
		WRITE_ONCE(bad, bad + 1);
		if (++ft->failures < 3)
			return;
		f.mask = 0;
		WRITE_ONCE(stage, err ? "SPI read / CRC error" : "Bad touch frame");
		if (ft->failures == 10 && err)
			input_set_poll_interval(in, 100);
	} else {
		if (ft->failures >= 10)
			input_set_poll_interval(in, 16);
		ft->failures = 0;
		if (frame == FT_INIT) {
			WRITE_ONCE(stage, "FT3683G FW init");
		} else {
			WRITE_ONCE(stage, simulation ? "QEMU simulated contacts" : "FT3683G ready");
			WRITE_ONCE(good, good + 1);
		}
	}
	for (i = 0; i < CONTACTS; i++) {
		if (!(f.mask & BIT(i)))
			continue;
		input_mt_slot(in, i);
		input_mt_report_slot_state(in, MT_TOOL_FINGER, true);
		input_report_abs(in, ABS_MT_POSITION_X, f.p[i].x);
		input_report_abs(in, ABS_MT_POSITION_Y, f.p[i].y);
	}
	input_mt_sync_frame(in);
	input_sync(in);
}

static int ft_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct gpio_desc *reset, *irq;
	struct input_dev *in;
	struct ft *ft;
	int i, err = -ENODEV;

	simulation = of_machine_is_compatible("linux,dummy-virt") &&
		of_property_read_bool(dev->of_node, "metroid,simulation");
	if (!simulation && !of_machine_is_compatible("nothing,metroid"))
		return -ENODEV;
	WRITE_ONCE(stage, "SPI setup");
	ft = devm_kzalloc(dev, sizeof(*ft), GFP_KERNEL);
	if (!ft)
		return -ENOMEM;
	ft->spi = spi;
	spi->bits_per_word = 8;
	err = spi_setup(spi);
	if (err)
		return err;
	{
		WRITE_ONCE(stage, "GPIO reset / IRQ");
		irq = devm_gpiod_get(dev, "irq", GPIOD_IN);
		if (IS_ERR(irq))
			return PTR_ERR(irq);
		ft->irq = irq;
		reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
		if (IS_ERR(reset))
			return PTR_ERR(reset);
		msleep(5);
		if (!simulation) {
			WRITE_ONCE(stage, "RPMh panel supplies");
			err = panel_power();
			if (err)
				return dev_err_probe(dev, err, "%s\n", power_note);
			msleep(5);
		}
		gpiod_set_value_cansleep(reset, 0);
		msleep(300);
		dev_info(dev, "INT asserted=%d\n", gpiod_get_value_cansleep(irq));
	}
	WRITE_ONCE(stage, "Reading panel ID");
	for (i = 0; i < 8; i++) {
		u8 hi;

		err = ft_read(ft, 0xa3, 1);
		if (!err) {
			hi = ft->rx[7];
			err = ft_read(ft, 0x9f, 1);
			if (!err) {
				WRITE_ONCE(ident, (hi << 8) | ft->rx[7]);
				break;
			}
		}
		WRITE_ONCE(bad, bad + 1);
		msleep(40);
	}
	if (err || ident != 0x5672) {
		if (err == -EBADMSG || err == -EPROTO)
			snprintf(id_note, sizeof(id_note), "RX %10phN INT %d",
				 ft->rx, gpiod_get_value_cansleep(irq));
		WRITE_ONCE(stage, !err ? "Unexpected chip ID" :
			   err != -EPROTO && err != -EBADMSG ? "SPI transfer failed" :
			   err == -EBADMSG && sample != 0 ? "ID CRC mismatch" :
			   sample == 0xff ? "No reply / MISO high" :
			   sample == 0 ? "No reply / MISO low" : "ID read / CRC error");
		return dev_err_probe(dev, err ?: -ENODEV, "ID %04x sample %02x\n", ident, sample);
	}
	WRITE_ONCE(stage, "Registering evdev");
	in = devm_input_allocate_device(dev);
	if (!in)
		return -ENOMEM;
	in->name = simulation ? "FT3683G QEMU SIM" : "Metroid FT3683G";
	in->id.bustype = BUS_SPI;
	in->id.product = ident;
	input_set_drvdata(in, ft);
	input_set_abs_params(in, ABS_MT_POSITION_X, 0, PANEL_X-1, 0, 0);
	input_set_abs_params(in, ABS_MT_POSITION_Y, 0, PANEL_Y-1, 0, 0);
	err = input_mt_init_slots(in, CONTACTS, INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (err)
		return err;
	err = input_setup_polling(in, ft_poll);
	if (err)
		return err;
	input_set_poll_interval(in, 16);
	input_set_max_poll_interval(in, 100);
	err = input_register_device(in);
	if (!err) {
		WRITE_ONCE(stage, "Waiting for evdev");
		dev_info(dev, "Usb7 ID 5672, %s\n", simulation ? "SIM" : "SPI");
	}
	return err;
}

static const struct spi_device_id ft_ids[] = { { "ft3683g", 0 }, {} };
static const struct of_device_id ft_match[] = { { .compatible = "focaltech,ft3683g" }, {} };
static struct spi_driver ft_driver = {
	.driver = { .name = "metroid-ft", .of_match_table = ft_match },
	.id_table = ft_ids, .probe = ft_probe,
};
static int __init ft_start(void)
{
	int err;

	proc_create_single("metroid_touch_debug", 0444, NULL, debug_show);
	proc_create_single("metroid_touch", 0444, NULL, status_show);
	err = platform_driver_register(&supply_driver);
	if (err)
		return err;
	return spi_register_driver(&ft_driver);
}
device_initcall(ft_start);
