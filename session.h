/* SPDX-License-Identifier: GPL-2.0-only */
/* Only PID 1 may open the line. Hand it to a scoped, non-root session.
 * A fresh PID namespace removes background jobs when its init exits.
 */
static int child, request, released;
static unsigned held;
static long deadline;
static long mono_ms(void)
{
	long ts[2];
	return call(113,1,(long)ts,0,0,0)<0 ? -1 : ts[0]*1000+ts[1]/1000000;
}
static void cancel_request(void)
{
	request=released=held=0;
}
static int local_consent(unsigned n,unsigned x,unsigned y)
{
	if (!n) released=1;
	if (!released || n!=1 || x<420 || x>=840 || y<2240 || y>=2800) {
		held=0;
		return 0;
	}
	return ++held>=16;
}
static void __attribute__((noreturn)) finish(int result)
{
	call(94,result,0,0,0,0);
	__builtin_unreachable();
}
static void __attribute__((noreturn)) run_session(int fd)
{
	static char *args[]={"/bin/sh","-i",0};
	static char *env[]={"HOME=/home/mobile","USER=mobile","LOGNAME=mobile",
		"PATH=/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin","TERM=vt100","PS1=mobile@kotost$ ","SHELL=/bin/sh",0};
	static const unsigned long limits[][3]={
		{0,20,20}, {1,4194304,4194304}, {4,0,0}, {6,24,24}, {7,64,64}, {9,33554432,33554432}
	};
	struct line_attrs t;
	long shell;
	if (fd<3 || call(29,fd,0x5401,(long)&t,0,0)<0) finish(120);
	t.in=0x100; t.out=5; t.ctrl=0x8bd; t.local=0x803b;
	t.cc[0]=3; t.cc[1]=28; t.cc[2]=127; t.cc[3]=21; t.cc[4]=4;
	t.cc[5]=0; t.cc[6]=1; t.cc[10]=26;
	if (call(29,fd,0x5404,(long)&t,0,0)<0 || call(25,fd,4,0,0,0)<0) finish(121);
	for (int i=0;i<3;i++)
		if (call(24,fd,i,0,0,0)<0) finish(122);
	if (call(436,3,0xffffffffUL,0,0,0)<0 ||
	    call(167,38,1,0,0,0)<0 || call(159,0,0,0,0,0)<0 ||
	    call(144,1000,0,0,0,0)<0 || call(146,1000,0,0,0,0)<0 ||
	    call(49,(long)"/home/mobile",0,0,0,0)<0) finish(123);
	for (unsigned i=0;i<sizeof(limits)/sizeof(*limits);i++)
		if (call(261,0,limits[i][0],(long)&limits[i][1],0,0)<0) finish(124);
	shell=call(220,17,0,0,0,0);
	if (shell<0) finish(125);
	if (!shell) {
		if (call(157,0,0,0,0,0)<0 || call(29,0,0x540e,0,0,0)<0) finish(126);
		call(221,(long)args[0],(long)args,(long)env,0,0);
		finish(127);
	}
	int result=0;
	while (call(260,shell,(long)&result,0,0,0)==-4) {}
	finish((result>>8)&255);
}
static void session_tick(unsigned n,unsigned x,unsigned y)
{
	long now;
	if (!child && !request) return;
	now=mono_ms();
	if (child) {
		int result=0;
		if (!configured || now<0 || now>=deadline) call(129,child,9,0,0,0);
		long r=call(260,child,(long)&result,1,0,0);
		if (r==child || r==-10) {
			child=0;
			stop_port();
			if (configured) {
				gs=rawport("/dev/ttyGS0");
				if (gs>=0) {
					call(29,gs,0x540b,0,0,0);
					append(result?"\r\nSession stopped\r\n":"\r\nSession closed\r\n");
					append("END Usb7\r\n");
				}
			}
		}
		return;
	}
	if (gs<0 || !configured || now<0 || now>=deadline) {
		cancel_request();
		if (gs>=0) append("Denied\r\nEND Usb7\r\n");
		return;
	}
	if (pending || !local_consent(n,x,y)) return;
	cancel_request();
	length=invalid=pos=end=0;
	long pid=call(220,0x20000000|17,0,0,0,0); /* CLONE_NEWPID, SIGCHLD */
	if (!pid) run_session(gs);
	if (pid<0) append("Session unavailable\r\nEND Usb7\r\n");
	else { child=pid; deadline=now+30000; }
}
