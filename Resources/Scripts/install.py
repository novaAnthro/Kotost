#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Apply only to a private clean copy of upstream 7.4."""
from pathlib import Path
import sys
import shutil

src = Path(sys.argv[1]).resolve()
here = Path(__file__).resolve().parent
monitor = here.parents[1] / 'Silicon/Qualcomm/SM8735Pkg/Drivers/Monitor'
changes = {}

def edit(name, anchor, replacement):
    file = src/name
    data = changes[file] if file in changes else file.read_text()
    if data.count(anchor) != 1:
        raise RuntimeError('Unexpected source or already patched: ' + name)
    changes[file] = data.replace(anchor, replacement)

edit('arch/arm64/include/asm/fixmap.h', '\tFIX_TEXT_POKE0,',
     '\tFIX_TEXT_POKE0,\n\tFIX_VOL_CORE, FIX_VOL_APID, FIX_VOL_CNFG, FIX_VOL_OBS,')
edit('arch/arm64/kernel/setup.c', '\tarm64_rsi_init();',
     '\tarm64_rsi_init();\n\t{\n\t\textern void metroid_vol3_init(void);\n\n\t\tmetroid_vol3_init();\n\t}')
edit('kernel/panic.c', '\tlocal_irq_enable();\n\tfor (i = 0; ; i += PANIC_TIMER_STEP)',
     '\t{\n\t\textern void metroid_vol3_panic(void);\n\n\t\tmetroid_vol3_panic();\n\t}\n\tlocal_irq_enable();\n\tfor (i = 0; ; i += PANIC_TIMER_STEP)')
edit('mm/slub.c', '\tBUG_ON(!n);\n\tset_freepointer(kmem_cache_node, n, NULL);',
     '\tBUG_ON(!n);\n\tpr_info("Metroid: SLUB first write VA=%px PA=%#llx\\n", n,\n\t\t(unsigned long long)virt_to_phys(n));\n\tset_freepointer(kmem_cache_node, n, NULL);')
make = src/'arch/arm64/kernel/Makefile'
changes[make] = make.read_text() + '\nobj-y += vol3.o\n'
edit('arch/arm64/kernel/setup.c', '\tefi_init();',
     '\tefi_init();\n\t{\n\t\textern void metroid_save_map(void);\n\t\tmetroid_save_map();\n\t}')
for name in ('vol3.h','vol3.c','metroid-monitor.h','tsens-sample.h'):
    shutil.copyfile(monitor/name,src/'arch/arm64/kernel'/name)
for path, data in changes.items():
    path.write_text(data)
import subprocess
subprocess.run([sys.executable,here/'add-touch.py',src],check=True)
