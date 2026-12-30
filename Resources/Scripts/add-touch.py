#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
from pathlib import Path
import sys, shutil
src = Path(sys.argv[1]).resolve()
root = Path(__file__).resolve().parents[2]
touch_src = root / 'Platforms/Nothing/MetroidPkg/Drivers/Touch'
usb_src = root / 'Silicon/Qualcomm/SM8735Pkg/Drivers/Usb'
target = src/'drivers/input/touchscreen'
for f in ['metroid-gpio.c','metroid-ft.c','ft-frame.h','metroid-sim.c','metroid-power.h']:
    shutil.copyfile(touch_src/f,target/f)
mk = target/'Makefile'
if 'metroid-ft.o' not in mk.read_text():
    with mk.open('a') as f:
        f.write('\nobj-y += metroid-gpio.o metroid-ft.o metroid-sim.o\n')
usb = src/'drivers/usb/dwc3'
shutil.copyfile(usb_src/'metroid-usb.c', usb/'metroid-usb.c')
mk = usb/'Makefile'
if 'metroid-usb.o' not in mk.read_text():
    with mk.open('a') as f:
        f.write('\nobj-$(CONFIG_USB_DWC3_GADGET) += metroid-usb.o\n')
shutil.copyfile(usb_src/'metroid-usb-seq.h', usb/'metroid-usb-seq.h')

# Match the POR hold used by Nothing's msm_eusb2_phy_init on Metroid.
path = src/'drivers/phy/phy-snps-eusb2.c'
data = path.read_text()
anchor = 'snps_eusb2_hsphy_write_mask(phy->base, QCOM_USB_PHY_UTMI_CTRL5, POR, POR);'
end = 'ret = phy->data->phy_init(p);'
hold = anchor + '\n\tif (of_machine_is_compatible("nothing,metroid"))\n\t\tudelay(10);'
notice = end + '\n\tif (!ret && of_machine_is_compatible("nothing,metroid"))\n\t\tdev_info(&p->dev, "Metroid eUSB2 init done\\n");'
if data.count(anchor) != 1 or data.count(end) != 1:
    raise RuntimeError('Unexpected Synopsys eUSB2 driver')
if hold not in data and notice not in data:
    if '#include <linux/of.h>' not in data:
        pos = data.index('#include <')
        data = data[:pos] + '#include <linux/of.h>\n' + data[pos:]
    path.write_text(data.replace(anchor, hold).replace(end, notice))
elif hold not in data or notice not in data:
    raise RuntimeError('Incomplete Metroid PHY changes')

# Instrument the existing dispatch sites only. No second reader of GEVNTCOUNT.
for name in ['metroid-events.h', 'metroid-observe.h']:
    shutil.copyfile(usb_src/name, usb/name)

def hook(path, changes):
    data = path.read_text()
    for anchor, replacement in changes:
        if data.count(replacement) == 1:
            continue
        if data.count(anchor) != 1:
            raise RuntimeError(f'Unexpected {path} at {anchor!r}')
        data = data.replace(anchor, replacement)
    if path.read_text() != data:
        path.write_text(data)

header = ('#include "io.h"', '#include "io.h"\n#include "metroid-observe.h"')
limit = ('dev_err(dwc->dev, "unknown endpoint event %d\\n", event->endpoint_event);',
         'dev_err_ratelimited(dwc->dev, "unknown endpoint event %d\\n", event->endpoint_event);')
hook(usb/'gadget.c', [header, limit,
    ('trace_dwc3_event(event->raw, dwc);',
     'metroid_event(event->raw);\n\ttrace_dwc3_event(event->raw, dwc);')])
start = 'ret = dwc3_send_gadget_ep_cmd(dep, DWC3_DEPCMD_STARTTRANSFER, &params);'
data = 'req->direction = !!dep->number;\n\n\tif (req->request.length == 0)'
hook(usb/'ep0.c', [header, limit,
    (start, start + '\n\tmetroid_start(ret);'),
    ('trace_dwc3_ctrl_req(dwc, ctrl);',
     'metroid_setup(ctrl->bRequestType, ctrl->bRequest,\n'
     '\t\t      le16_to_cpu(ctrl->wValue), le16_to_cpu(ctrl->wLength));\n'
     '\ttrace_dwc3_ctrl_req(dwc, ctrl);'),
    (data, 'metroid_data(dep->number, req->request.length);\n\t' + data)])
