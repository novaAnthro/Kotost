// SPDX-License-Identifier: GPL-2.0-only
/* Run the handoff sequence with mock RPMh and MMIO. No device access. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint32_t u32;
typedef uint8_t u8;
#define BIT(n) (1U << (n))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define __iomem
#define CMD_DB_HW_VRM 4
#define RPMH_ACTIVE_ONLY_STATE 2
struct device { int dummy; };
struct tcs_cmd { u32 addr, data; };
static struct device client;
static const char *const ids[] = {"ldob3","ldob4","ldob2","ldob7","ldob17"};
static const u32 low[] = {880,1200,880,1800,2700};
static const u32 high[] = {950,1200,925,1800,3544};
static u32 base[5], type[5], mv[5], en[5], gcc[0x98/4], phy, ref, eud;
#define SLEEP gcc[0x28/4]
static struct tcs_cmd votes[9];
static struct { void *p; u32 val; } trace[6];
static int nr, nw, nm, fail_r, fail_w, stuck, bad_mv, ticks, settle, holds;
static void *drop;
static int idx(const char *name)
{
	for (int i=0;i<5;i++) if (!strcmp(ids[i],name)) return i;
	assert(0);
}
static u32 cmd_db_read_addr(const char *id) { return base[idx(id)]; }
static u32 cmd_db_read_slave_id(const char *id) { return type[idx(id)]; }
static void msleep(int n) { assert(n==3); settle++; }
static void udelay(int n) { assert(n==2); ticks++; }
static void usleep_range(int a,int b) { assert(a==100 && b==150); holds++; }
static u32 readl(void *p) { return *(u32 *)p; }
static void writel(u32 v,void *p)
{
	assert(nm<6 && (p==gcc || p==&phy || p==&SLEEP || p==&ref));
	trace[nm].p=p;
	trace[nm++].val=v;
	if (p!=drop) *(u32 *)p=v;
}
static int rpmh_read(struct device *d,struct tcs_cmd *c)
{
	assert(d==&client && !nm);
	if (++nr==fail_r) return -ETIMEDOUT;
	for (int i=0;i<5;i++) {
		if (c->addr==base[i]+4) { c->data=en[i]; return 0; }
		if (c->addr==base[i]) { assert(en[i]); c->data=mv[i]; return 0; }
	}
	assert(0);
}
static int rpmh_write(struct device *d,int state,const struct tcs_cmd *c,u32 n)
{
	assert(d==&client && state==RPMH_ACTIVE_ONLY_STATE && n==1);
	assert(nr>=5 && nw<9 && !nm);
	votes[nw++]=*c;
	if (nw==fail_w) return -ETIMEDOUT;
	for (int i=0;i<3;i++) {
		if ((c->addr & ~15U)!=base[i]) continue;
		assert(!en[i]);
		if (c->addr==base[i]) mv[i]=c->data+(bad_mv==i ? 100 : 0);
		else if (c->addr==base[i]+4) en[i]=(stuck==i ? 0 : c->data);
		else assert(c->addr==base[i]+8 && c->data==7);
		return 0;
	}
	assert(0); /* Includes any write to repeater supplies. */
}
#include "metroid-usb-seq.h"
static struct usb_hw h;
static void setup(u32 mask)
{
	nr=nw=nm=fail_r=fail_w=ticks=settle=holds=0;
	bad_mv=stuck=-1;
	drop=NULL;
	for (int i=0;i<5;i++) {
		base[i]=0x40100+0x20*i; type[i]=4;
		mv[i]=low[i]; en[i]=(mask>>i)&1;
	}
	memset(gcc,0,sizeof(gcc));
	gcc[0]=0x20; phy=0x40; ref=0x10; eud=0; SLEEP=2;
	gcc[1]=BIT(31);
	gcc[0x18/4]=gcc[0x2c/4]=gcc[0x90/4]=gcc[0x94/4]=1;
	h=(struct usb_hw){.gcc=gcc,.phy_bcr=&phy,.ref=&ref,.eud=&eud,.client=&client};
}
static void expect(int i,void *p,u32 val)
{
	assert(i<nm && trace[i].p==p && trace[i].val==val);
}
static void blocked(int err)
{
	assert(prepare_usb(&h)==err && !nw && !nm);
}
int main(void)
{
	for (u32 mask=0;mask<32;mask++) for (int clocks=0;clocks<4;clocks++) {
		setup(mask);
		if (clocks&1) SLEEP|=1;
		if (clocks&2) ref|=1;
		assert(!prepare_usb(&h) && h.before==mask && h.rep==mask/8);
		int k=0;
		for (int i=0;i<3;i++) {
			if (mask&BIT(i)) continue;
			assert(votes[k].addr==base[i] && votes[k].data==low[i]); k++;
			assert(votes[k].addr==base[i]+8 && votes[k].data==7); k++;
			assert(votes[k].addr==base[i]+4 && votes[k].data==1); k++;
		}
		assert(nw==k && settle==nw/3 && holds==5);
		k=0;
		if (!(clocks&1)) expect(k++,&SLEEP,3);
		if (!(clocks&2)) expect(k++,&ref,0x11);
		expect(k++,gcc,0x21); expect(k++,gcc,0x20);
		expect(k++,&phy,0x41); expect(k++,&phy,0x40);
		assert(nm==k && phy==0x40 && gcc[0]==0x20);
	}
	setup(0); eud=1; blocked(-EBUSY);
	setup(0); gcc[1]=0; blocked(-EHOSTDOWN);
	setup(0); gcc[1]|=1; blocked(-EHOSTDOWN);
	int off[]={0x18,0x2c,0x90,0x94};
	for (int i=0;i<4;i++) {
		setup(0); gcc[off[i]/4]=0; blocked(-EHOSTDOWN);
		setup(0); gcc[off[i]/4]|=BIT(31); blocked(-EHOSTDOWN);
	}
	setup(0); phy|=1; blocked(-EBUSY);
	setup(0); gcc[0]|=1; blocked(-EBUSY);
	setup(0); ref=~0U; blocked(-EIO);
	setup(0); SLEEP=~0U; blocked(-EIO);
	for (int i=0;i<5;i++) {
		setup(0); type[i]=3; blocked(-ENODEV);
		setup(0); base[i]=0; blocked(-ENODEV);
		setup(0); base[i]+=4; blocked(-ENODEV);
		setup(0); base[i]=base[(i+1)%5]; blocked(-EINVAL);
		setup(BIT(i)); mv[i]=high[i]+8; blocked(-ERANGE);
		setup(BIT(i)); mv[i]=low[i]-8; blocked(-ERANGE);
		setup(31); mv[i]=high[i]+7; assert(!prepare_usb(&h) && !nw);
	}
	for (int i=1;i<=11;i++) {
		setup(0); fail_r=i;
		assert(prepare_usb(&h)==-ETIMEDOUT && nr==i && !nm);
		assert(nw==(i<=5 ? 0 : 3*((i-4)/2)));
	}
	for (int i=1;i<=9;i++) {
		setup(0); fail_w=i;
		assert(prepare_usb(&h)==-ETIMEDOUT && nw==i && !nm);
	}
	for (int i=0;i<3;i++) {
		setup(0); stuck=i;
		assert(prepare_usb(&h)==-EIO && nw==3*(i+1) && !nm);
		setup(0); bad_mv=i;
		assert(prepare_usb(&h)==-ERANGE && nw==3*(i+1) && !nm);
	}
	setup(31); drop=&SLEEP;
	assert(prepare_usb(&h)==-ETIMEDOUT && ticks==100 && nm==1);
	setup(31); drop=&ref;
	assert(prepare_usb(&h)==-EIO && nm==2);
	setup(31); drop=gcc;
	assert(prepare_usb(&h)==-EIO && nm==4); expect(3,gcc,0x20);
	setup(31); drop=&phy;
	assert(prepare_usb(&h)==-EIO && nm==6); expect(5,&phy,0x40);
	puts("PASS USB handoff: 128 rail/clock states, VRM order, repeater read-only, EUD, GDSC, CBCR, BCR, timeouts, readback");
}
