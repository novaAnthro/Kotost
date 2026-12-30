/* SPDX-License-Identifier: GPL-2.0-only */
/* Host-side test, compiled only into the separate QEMU test kernel. */
static void test_acm(void)
{
	static int host=-1, started, done;
	static unsigned received, frames;
	static char transcript[96000];
	static const char query[]="ping\r\nstatus\ntemp\nmemory\ndmesg\ntouch\nshell\n";
	if (done || serial<0 || gs<0) return;
	if (host<0) host=rawport("/dev/ttyACM0");
	if (host<0) return;
	if (!started) {
		long n=call(64,host,(long)query,sizeof(query)-1,0,0);
		if (n!=(long)sizeof(query)-1) return;
		started=1;
	}
	long n=call(63,host,(long)(transcript+received),sizeof(transcript)-1-received,0,0);
	if (n<=0) return;
	for (long i=0;i<n;i++) {
		received++;
		if (received<10 || transcript[received-1]!='\n') continue;
		int match=1;
		for (int j=0;j<10;j++)
			if (transcript[received-10+j]!="END Usb7\r\n"[j]) match=0;
		frames+=match;
	}
	transcript[received]=0;
	if (frames==7 && started==1 && has(transcript,"mobile@kotost$ ")) {
		static const char script[]="id\nuname -r\ncat /etc/os-release\ncat /sys/class/thermal/thermal_zone0/temp\necho kotost >sample\ncat sample\nexit\n";
		call(64,host,(long)script,sizeof(script)-1,0,0); started=2;
	}
	if (frames==8 && started==2) {
		call(64,host,(long)"ping\n",5,0,0); started=3;
	}
	if (frames==9) {
		call(25,serial,4,0,0,0); /* F_SETFL: blocking test transcript */
		call(64,serial,(long)"BEGIN ACM TEST\n",15,0,0);
		for (unsigned j=0;j<received;) {
			long k=call(64,serial,(long)(transcript+j),received-j,0,0);
			if (k<=0) break;
			j+=k;
		}
		out("DONE ACM TEST\n"); flush(serial);
		done=1;
	}
}
