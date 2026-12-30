// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static int serial=-1, cols=78, rows=87;
static char status[192], output[70000], screen[100][100];
static unsigned sent_bytes, write_calls, y, x;
static long call(long nr,long fd,long addr,long len,long d,long e)
{
	(void)d; (void)e;
	if (nr==57) return 0;
	assert(nr==64 && fd==7 && len>0 && len<=512);
	if ((++write_calls%7)==0) return -11;
	if (len>127) len=127;
	assert(sent_bytes+(size_t)len<=sizeof(output));
	memcpy(output+sent_bytes,(void *)addr,len);
	sent_bytes+=len;
	return len;
}
static long openfile(const char *name,int flags){(void)name; (void)flags; return -1;}
static void row(int r){y=r; x=0; memset(screen[y],0,100);}
static void ch(char c){assert(x<77); screen[y][x++]=c;}
static void out(const char *s){while(*s) ch(*s++);}
static void num(unsigned n){(void)n;}
#include "usb-console.h"
int main(void)
{
	assert(!local_consent(1,630,2500));
	assert(!local_consent(0,0,0));
	for (int i=0;i<20;i++) assert(!local_consent(2,630,2500));
	for (int i=0;i<20;i++) assert(!local_consent(1,630,1400));
	for (int i=0;i<15;i++) assert(!local_consent(1,630,2500));
	assert(local_consent(1,630,2500));
	cancel_request(); assert(!held && !released);
	update_port();
	assert(!configured && gs==-1);
	strcpy(events_text,"EV 45 zero 1 bad 1 first 00000000 last 00000042\nRST 1 CON 1 DIS 0 SETUP 2 DESC 1 ADDR 1 CFG 0\nEP0 start 4 done 3 err 0 data IN 18 req 8006/0100/18");
	strcpy(state,"default"); strcpy(speed,"high-speed");
	show_port();
	assert(strstr(screen[rows-5],"zero 1") && strstr(screen[rows-4],"DESC 1"));
	assert(strstr(screen[rows-3],"8006/0100/18") && strstr(screen[rows-2],"default"));
	gs=7;
	pending=65536;
	for (unsigned i=0;i<pending;i++) reply[i]=(char)(i%251);
	for (int k=0;k<200 && pending;k++) pump_port();
	assert(!pending && sent_bytes==65536 && !memcmp(output,reply,sent_bytes));
	pending=7; sent=3; length=4; pos=1; end=2;
	stop_port();
	assert(gs==-1 && !(pending|sent|length|pos|end));
	puts("PASS USB console: event rows, 64 KiB through partial writes and EAGAIN, disconnect cleanup");
}
