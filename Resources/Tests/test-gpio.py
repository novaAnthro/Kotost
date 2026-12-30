#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build the actual mux and pin output functions against fake MMIO."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
s = (Path(__file__).resolve().parents[2] / 'Platforms/Nothing/MetroidPkg/Drivers/Touch/metroid-gpio.c').read_text()
body = s[s.index('enum { MISO'):s.index('static int pins_probe')]
prefix = r"""
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#define BIT(n) (1u<<(n))
#define GENMASK(h,l) ((BIT((h)+1)-1) & ~(BIT(l)-1))
#define WRITE_ONCE(a,v) ((a)=(v))
#define __iomem
#define GPIO_LINE_DIRECTION_IN 1
#define GPIO_LINE_DIRECTION_OUT 0
typedef uint32_t u32;
struct gpio_chip { int dummy; };
#define gpiochip_get_data(x) ((struct mtpins *)(x))
static u32 regs[2];
static int reject;
static u32 readl(void *p) {return *(u32*)p;}
static void writel(u32 n,void *p) {
    if (reject && p==(void*)regs) n &= ~BIT(12);
    *(u32*)p = n;
}
"""
tests = r"""
int main(void)
{
    struct mtpins t={0};
    for (unsigned p=0;p<NPINS;p++) {
        assert(!available(p,~0u));
        for(unsigned v=0;v<0x2000;v++)
            if ((v&0x1800)==0x800)
                assert(available(p,v)==(p==RST_N && v==0x801));
    }
    t.pin[RST_N]=regs;
    t.saved[RST_N]=regs[0]=0x801;
    assert(!pin_out(&t.gc,RST_N,0));
    assert(regs[0]==0x1ac3 && regs[1]==0);
    assert(!pin_set(&t.gc,RST_N,1) && regs[1]==2);
    pin_free(&t.gc,RST_N);
    assert(regs[0]==0x801 && regs[1]==0);
    reject=1;
    assert(pin_out(&t.gc,RST_N,0)==-EBUSY);
    assert(regs[0]==0x801 && metroid_gpio_blocked==189);
    regs[0]=0x805;
    assert(pin_out(&t.gc,RST_N,1)==-EBUSY);
    assert(regs[0]==0x805 && regs[1]==0);
    puts("PASS GPIO189 0x801 -> 0x1ac3, output latch, restore, blocked readback, EGPIO exclusions");
}
"""
with TemporaryDirectory() as d:
    exe = Path(d)/'test'
    subprocess.run(['gcc','-Wall','-Werror','-Wno-unused-function','-x','c','-','-o',exe],
                   input=prefix+body+tests,text=True,check=True)
    subprocess.run([exe],check=True)
