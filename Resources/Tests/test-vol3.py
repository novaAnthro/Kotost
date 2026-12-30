#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Compile actual gesture and reset code with a mock timer and mock SMCCC."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

src = Path(__file__).resolve().parents[2] / 'Silicon/Qualcomm/SM8735Pkg/Drivers/Monitor'
code = (src / 'vol3.c').read_text()
reset = code[code.index('#define GH_WDT'):code.index('static bool poll_key')]
prefix = r"""
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include "vol3.h"
static int fail, already, count, waited, calls[10];
struct arm_smccc_res { int a0, a1; };
#define PSCI_0_2_FN_SYSTEM_RESET 9
#define ARM_SMCCC_CALL_VAL(x,y,z,n) n
#define arm_smccc_1_1_smc(n,a,...) mock(n,a,__VA_ARGS__)
#define local_irq_save(x) ((x)=1)
#define local_irq_restore(x) assert(x)
#define mock(n,a,...) dispatch(n,a,(int[]){0},__VA_ARGS__)
#include <stdarg.h>
static void dispatch(int n,int a,int *pad,...){
    va_list ap;
    va_start(ap,pad);
    calls[count++]=n;
    if(n==8){assert(a==500);assert(va_arg(ap,int)==1000);}
    if(n==5)assert(a==3);
    if(n==9){assert(!a);assert(!va_arg(ap,int));assert(!va_arg(ap,int));}
    struct arm_smccc_res *res=va_arg(ap,struct arm_smccc_res *);
    res->a0=(fail==n)?-1:0;
    res->a1=already;
    va_end(ap);
}
static void wait_ms(int n){ waited=n; }
"""
suffix = r"""
static struct vol3_state s;
static unsigned int t, fired;
static void hold(int key,int ms){
    for(int j=0;j<ms;j+=10) {
        fired+=vol3_sample(&s,key,t,1000);
        t+=10;
    }
}
static void start(void){s=(struct vol3_state){0};t=fired=0;}
static void click(void){hold(1,100);hold(0,100);}
static void test_reset(int on,int error,int expected,int delay) {
    already=on; fail=error; count=waited=0;
    vol3_reset();
    int actual=0;
    for(int i=0;i<count;i++)actual=10*actual+calls[i];
    assert(actual==expected && waited==delay);
}
int main(void){
    start();hold(0,90);click();click();assert(!fired);
    hold(1,150);assert(!fired);hold(0,90);assert(fired==1);
    start();hold(1,1300);hold(0,80);click();click();assert(!fired);
    start();hold(0,90);click();hold(1,1200);hold(0,100);click();assert(!fired);
    start();hold(0,90);click();click();hold(0,2000);click();assert(!fired);
    start();hold(0,90);click();hold(-1,10);hold(0,100);click();click();assert(!fired);
    start();hold(0,90);click();click();t+=400;hold(0,100);click();assert(!fired);
    start();hold(0,90);for(int i=0;i<20;i++){hold(1,20);hold(0,20);}
    click();click();assert(!fired);click();assert(fired==1);
    puts("PASS Vol- sequence, third release, held at entry, long hold, timeout, read error, gap, bounce");
    test_reset(0,0,68579,1600);test_reset(1,0,6879,1600);
    test_reset(0,6,69,0);test_reset(0,8,689,0);test_reset(0,5,6859,0);
    test_reset(0,7,68579,1600);
    puts("PASS mock watchdog disabled/enabled, SMC errors, PSCI fallback if execution continues");
}
"""
with TemporaryDirectory() as tmp:
    exe = Path(tmp)/'test'
    subprocess.run(['cc','-Wall','-Werror','-I',src,'-x','c','-','-o',exe],
                   input=prefix+reset+suffix, text=True, check=True)
    subprocess.run([exe],check=True)
