// SPDX-License-Identifier: GPL-2.0-only
/* Freestanding arm64 initramfs. No persistent storage or networking. */
#include "ft-frame.h"
static long call(long nr, long a, long b, long c, long d, long e)
{
	register long x8 asm("x8") = nr;
	register long x0 asm("x0") = a, x1 asm("x1") = b, x2 asm("x2") = c;
	register long x3 asm("x3") = d, x4 asm("x4") = e;
	asm volatile("svc #0" : "+r"(x0) : "r"(x8),"r"(x1),"r"(x2),"r"(x3),"r"(x4) : "memory","cc");
	return x0;
}
static long openfile(const char *name, int flags)
{
	return call(56,-100,(long)name,flags,0,0);
}
static char buf[2048];
static unsigned used;
static void ch(char c) { if (used < sizeof(buf)) buf[used++] = c; }
static void out(const char *s) { while (*s) ch(*s++); }
static void num(unsigned n)
{
	if (n >= 10) num(n/10);
	ch('0'+n%10);
}
static void flush(int fd)
{
	unsigned pos = 0;
	while (pos < used) {
		long n = call(64,fd,(long)buf+pos,used-pos,0,0);
		if (n <= 0) break;
		pos += n;
	}
	used = 0;
}
static void move(int row, int col)
{
	out("\033["); num(row); ch(';'); num(col); ch('H');
}
static void row(int r) { move(r,2); out("\033[0m\033[K"); }
struct event { long sec, usec; unsigned short type, code; int value; };
_Static_assert(sizeof(struct event) == 24, "evdev ABI");
static struct event events[64];
static struct ft_point p[CONTACTS], shown[CONTACTS];
static int slot, serial = -1, lost;
static unsigned mask, active;
static char status[192];
static int cols=50, rows=18;

#include "usb-console.h"

static void read_status(void)
{
	int fd = openfile("/proc/metroid_touch",0);
	long n;
	status[0]=0;
	if (fd < 0) return;
	n = call(63,fd,(long)status,sizeof(status)-1,0,0);
	call(57,fd,0,0,0,0);
	if (n <= 0) return;
	status[n]=0;
	if (serial < 0 && n>=4 && status[n-4]=='S' && status[n-3]=='I' && status[n-2]=='M')
		serial = openfile("/dev/ttyAMA0",1|2048);
}
static unsigned count(void)
{
	unsigned n=0;
	for (int i=0; i<CONTACTS; ++i) n+=(active>>i)&1;
	return n;
}
static void point(int i)
{
	ch('#'); num(i); out(" X "); num(shown[i].x); out(" Y "); num(shown[i].y);
}
static void accept(struct event *e)
{
	int v=e->value;
	if (e->type==0 && e->code==3) { lost=1; return; }
	if (e->type==0 && e->code==0) {
		unsigned prev=active;
		active=mask;
		for (int i=0; i<CONTACTS; ++i) shown[i]=p[i];
		if (serial>=0 && prev!=active) {
			out("Usb7 SIM fingers "); num(count());
			for (int i=0; i<CONTACTS; ++i)
				if (active & (1u<<i)) { ch(' '); point(i); }
			ch('\n'); flush(serial);
		}
	}
	if (e->type!=3) return;
	if (e->code==0x2f) slot=v;
	if ((unsigned)slot>=CONTACTS) return;
	if (e->code==0x39) {
		if (v<0) mask &= ~(1u<<slot);
		else mask |= 1u<<slot;
	}
	if (e->code==0x35 && (unsigned)v<PANEL_X) p[slot].x=v;
	if (e->code==0x36 && (unsigned)v<PANEL_Y) p[slot].y=v;
}
static void marker(int i, int clear)
{
	int h=rows-10-((serial<0 && rows>=23)?5:0), w=h*9/10;
	if (w>cols-4) w=cols-4;
	move(8 + shown[i].y*(h-1)/(PANEL_Y-1), (cols-w)/2+1+shown[i].x*(w-1)/(PANEL_X-1));
	if (clear) ch(' ');
	else { out("\033[1;30;46m"); num(i); out("\033[0m"); }
}
static void line(int r)
{
	int w=(rows-10-((serial<0 && rows>=23)?5:0))*9/10;
	if (w>cols-4) w=cols-4;
	move(r,(cols-w)/2+1);
	out("\033[36m");
	for(int i=0; i<w; i++) ch('-');
	out("\033[0m");
}
static void panel(unsigned tick, int fd)
{
	row(1); out("\033[1;36mMETROID  /  Linux 7.4  /  Usb7  /  Kotost");
	row(2); out("PID 1  +"); num(tick); out("   evdev "); out(fd<0?"waiting":"open");
	row(6); row(5); row(4); row(3); out("\033[1;33m");
	if (!status[0]) out("No proc status");
	int line_no=3;
	for (char *s=status; *s; s++) {
		if (*s=='\n') { if (s[1]) row(++line_no); }
		else ch(*s);
	}
	if (line_no < 6) {
		row(6); out("\033[1;32mFingers "); num(count());
		for (int i=0; i<CONTACTS; ++i)
			if (active & (1u<<i)) { out("    "); point(i); break; }
	}
	show_port();
	row(rows-1); out(serial>=0?"QEMU simulation  /  synthetic input":"Volume Down x3 in 2s  /  reboot");
	line(7);
}
__attribute__((noreturn)) void _start(void)
{
	static const long delay[2]={0,24000000};
	unsigned short size[4];
	int fd=-1;
	call(40,(long)"devtmpfs",(long)"/dev",(long)"devtmpfs",0,0);
	call(40,(long)"sysfs",(long)"/sys",(long)"sysfs",0,0);
	call(40,(long)"proc",(long)"/proc",(long)"proc",0,0);
	call(40,(long)"tmpfs",(long)"/tmp",(long)"tmpfs",6,(long)"mode=1777,size=8m");
	call(40,(long)"tmpfs",(long)"/home/mobile",(long)"tmpfs",6,(long)"mode=700,uid=1000,gid=1000,size=16m");
	if (!call(29,1,0x5413,(long)size,0,0) && size[0]>=14 && size[1]>=40) {
		rows=size[0]; cols=size[1];
	}
	out("\033[0m\033[2J\033[?25l");
	flush(1);
	for (unsigned t=0;;t++) {
		int refresh=!(t%20);
		if (refresh) {
			read_status();
			update_port();
			if (serial<0 && !configured && !(t%80)) scan_usb();
			if (fd<0) fd=openfile("/dev/input/event0",2048);
		}
		pump_port();
#ifdef USB_LOOPBACK
		test_acm();
#endif
		if (fd>=0) {
			int erased=0;
			for (int j=0;j<8;j++) {
				long n=call(63,fd,(long)events,sizeof(events),0,0);
				if (n==-11 || n==-4) break;
				if (n<=0) lost=1;
				if (!lost && !erased) {
					erased=1;
					for (int i=0;i<CONTACTS;i++)
						if (active&(1u<<i)) marker(i,1);
					flush(1);
				}
				if (!lost) for (long k=0;k<n/24 && !lost;k++) accept(events+k);
				refresh=1;
				if (lost) {
					call(57,fd,0,0,0,0);
					fd=-1; slot=lost=mask=active=0;
					out("\033[2J");
					break;
				}
			}
		}
		if (request || child) {
			int i=0;
			while (i<CONTACTS && !(active&(1u<<i))) ++i;
			int old=request, pid=child;
			session_tick(count(),i<CONTACTS?shown[i].x:0,i<CONTACTS?shown[i].y:0);
			if (old!=request || pid!=child) refresh=1;
		}
		if (refresh) {
			panel((unsigned)(mono_ms()/1000),fd);
			for (int i=0;i<CONTACTS;i++) if (active&(1u<<i)) marker(i,0);
			flush(1);
		}
		call(101,(long)delay,0,0,0,0);
	}
}
