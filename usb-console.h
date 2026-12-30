/* SPDX-License-Identifier: GPL-2.0-only */
/* Diagnostic mode owns ttyGS0 until local approval of a shell session. */
struct line_attrs { unsigned in, out, ctrl, local; unsigned char line, cc[19]; };
static char state[32], speed[24], handoff[80];
static char events_text[384], temps[384], memtext[2048];
static int gs = -1, configured;
static char reply[65536+256], command[32], incoming[128];
static unsigned sent, pending, length, pos, end, invalid, commands;

static int same(const char *s, const char *t)
{
	while (*s && *s == *t) { s++; t++; }
	return *s == *t;
}
static void attr(const char *name, char *dst, unsigned cap)
{
	long fd = openfile(name, 0), n = 0;
	if (fd >= 0) {
		n = call(63,fd,(long)dst,cap-1,0,0);
		call(57,fd,0,0,0,0);
	}
	if (n < 0) n = 0;
	while (n && dst[n-1]=='\n') --n;
	dst[n]=0;
}
static int rawport(const char *path)
{
	/* arm64 kernel termios ABI */
	struct line_attrs t;
	_Static_assert(sizeof(t)==36, "TCGETS size");
	long fd=openfile(path,2|2048|256);
	if (fd<0) return -1;
	if (call(29,fd,0x5401,(long)&t,0,0)<0) goto fail;
	t.in=t.out=t.local=0;
	t.ctrl=0x8bd; /* CLOCAL, CREAD, CS8, B9600 */
	t.cc[6]=1; t.cc[5]=0;
	if (call(29,fd,0x5402,(long)&t,0,0)<0) goto fail;
	return fd;
fail:
	call(57,fd,0,0,0,0);
	return -1;
}
static void cancel_request(void);
static void stop_port(void)
{
	if (gs>=0) call(57,gs,0,0,0,0);
	gs=-1;
	cancel_request();
	sent=pending=length=pos=end=invalid=0;
}
static int session_active(void);
static void update_port(void)
{
#ifdef USB_LOOPBACK
#define UDC_PATH "/sys/class/udc/dummy_udc.0/"
#else
#define UDC_PATH "/sys/class/udc/a600000.dwc3/"
#endif
	attr(UDC_PATH "state",state,sizeof(state));
	attr(UDC_PATH "current_speed",speed,sizeof(speed));
	attr("/proc/metroid_usb",handoff,sizeof(handoff));
	attr("/proc/metroid_events",events_text,sizeof(events_text));
	attr("/proc/metroid_temp",temps,sizeof(temps));
	configured=same(state,"configured");
	if (!configured) stop_port();
	else if (gs<0 && !session_active()) gs=rawport("/dev/ttyGS0");
}
static void append(const char *s)
{
	while (*s && pending<sizeof(reply)) reply[pending++]=*s++;
}
#include "session.h"
static int session_active(void) { return child!=0; }
static void respond(void)
{
	command[length]=0;
	if (!invalid && same(command,"ping")) append("PONG Metroid Usb7\r\n");
	else if (!invalid && same(command,"status")) {
		append("Metroid Linux 7.4 Usb7\r\nUSB ");
		append(state); append(" "); append(speed); append("\r\n");
		append(handoff); append("\r\n"); append(events_text); append("\r\n"); append(status);
	} else if (!invalid && same(command,"temp")) {
		attr("/proc/metroid_temp",temps,sizeof(temps));
		append(temps[0]?temps:"TSENS unavailable"); append("\r\n");
	} else if (!invalid && same(command,"memory")) {
		long fd=openfile("/proc/metroid_map",0);
		attr("/proc/meminfo",memtext,sizeof(memtext));
		append(memtext); append("\r\n");
		if (fd>=0) {
			for (int i=0;i<32;i++) {
				long n=call(63,fd,(long)memtext,sizeof(memtext)-1,0,0);
				if (n<=0) break;
				memtext[n]=0; append(memtext);
			}
			call(57,fd,0,0,0,0);
		}
		append("\r\n");
	} else if (!invalid && same(command,"touch")) {
		char details[384];
		attr("/proc/metroid_touch_debug",details,sizeof(details));
		append(status); append(details); append("\r\n");
	} else if (!invalid && same(command,"shell") && !request) {
		long now=mono_ms();
		if (now>=0) {
			request=1; deadline=now+12000;
			append("Hold bottom center on phone to allow mobile shell\r\n");
		} else append("Denied\r\n");
	} else if (!invalid && same(command,"cancel")) {
		cancel_request(); append("Cancelled\r\n");
	} else if (!invalid && same(command,"dmesg")) {
		/* SYS_syslog, SYSLOG_ACTION_READ_ALL. Does not drain the log. */
		long n=call(116,3,(long)reply,65536,0,0);
		if (n>0 && n<=65536) pending=n;
		else append("log unavailable");
		append("\r\n");
	} else append("Commands: ping status touch temp memory dmesg shell cancel help\r\n");
	append("END Usb7\r\n");
	length=invalid=0;
	++commands;
}
static void pump_port(void)
{
	if (gs<0 || child) return;
	if (!pending && pos==end) {
		long n=call(63,gs,(long)incoming,sizeof(incoming),0,0);
		if (n==-11 || n==-4) return;
		if (n<=0) {stop_port(); return;}
		pos=0; end=n;
	}
	while (!pending && pos<end) {
		unsigned char c=incoming[pos++];
		if (c=='\n' || c=='\r') {
			if (length || invalid) respond();
		} else if (c<32 || c>126 || length>=sizeof(command)-1) invalid=1;
		else command[length++]=c;
	}
	/* One owner per response, bounded work per pass, retry partial writes.
	 * ttyGS0 owns bytes after acceptance. The gadget driver handles USB IN.
	 */
	for (unsigned batch=0;pending && batch<8;batch++) {
		unsigned chunk=pending-sent;
		if (chunk>512) chunk=512;
		long n=call(64,gs,(long)(reply+sent),chunk,0,0);
		if (n==-11 || n==-4) return;
		if (n<=0) {stop_port(); return;}
		sent+=n;
		if (sent==pending) sent=pending=0;
	}
}
/* Keep recent relevant printk lines visible if Windows cannot enumerate.
 * The diagnostic buffer is independent of queued ACM replies.
 */
static char logbuf[65537], loglines[5][76];
static unsigned entries, phy_init_seen;
static int has(const char *s, const char *word)
{
	for (;*s;++s) {
		int i=0;
		while (word[i] && s[i]==word[i]) ++i;
		if (!word[i]) return 1;
	}
	return 0;
}
static void scan_usb(void)
{
	long n=call(116,3,(long)logbuf,sizeof(logbuf)-1,0,0);
	if (n<=0 || n>65536) return;
	logbuf[n]=0;
	entries=0;
	for (char *s=logbuf;*s;) {
		char *next=s;
		while (*next && *next!='\n') ++next;
		if (*next) *next++=0;
		if (has(s,"Metroid eUSB2 init done")) phy_init_seen=1;
		if (has(s,"dwc3") || has(s,"DWC3") || has(s,"UDC core") ||
		    has(s,"a600000") || has(s,"g_serial") || has(s,"Metroid USB") || has(s,"eusb2") || has(s,"88e3000")) {
			char *d=loglines[entries++%5], *q=s;
			while (*q && *q!=']') ++q;
			if (*q) s=q+1;
			int i=0;
			for (;*s && i<75;++s)
				if (*s>=32 && *s<=126) d[i++]=*s;
			d[i]=0;
		}
		s=next;
	}
}
static void show_port(void)
{
	if (serial<0 && rows>=23) {
		int live=events_text[0]!=0;
		int logs=live?2:5;
		int base=entries>(unsigned)logs ? (int)entries-logs : 0;
		const char *stats=events_text;
		for (int i=0;i<5;i++) {
			row(rows-7+i);
			if (i>=logs) {
				int j=0;
				while (*stats && *stats!='\n') {
					if (j++<cols-3) ch(*stats);
					stats++;
				}
				if (*stats) stats++;
			} else if (!configured && (unsigned)(base+i)<entries) {
				const char *s=loglines[(base+i)%5];
				for (int j=0;s[j] && j<cols-3;j++) ch(s[j]);
			}
		}
	}
	if (rows>=23 && temps[0]) {
		row(rows-7);
		out("\033[1;33m");
		for (int j=0; temps[j] && temps[j]!='\n' && j<cols-3; j++) ch(temps[j]);
		out("\033[0m");
	}
	if (request || child) {
		row(rows-3);
		out(request?"\033[1;33mUSB shell? HOLD BOTTOM CENTER to allow":"\033[1;32mUSB shell active / mobile");
	}
	row(rows-2);
	out("USB ");
	if (state[0]) { out(state); ch(' '); out(speed); }
	else {
		out(handoff[0]?handoff:"no UDC");
		if (phy_init_seen && cols>=72) out(" PHY init");
	}
	if (gs>=0) { out(" ACM "); num(commands); }
	else if (configured) out(" tty error");
}
#ifdef USB_LOOPBACK
#include "usb-loopback.h"
#endif
