// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ft-frame.h"

int main(void)
{
	struct ft_frame f;
	unsigned char r[FRAME+9]={0};
	unsigned char b[FRAME]={0};
	unsigned int i;
	/* CRC-16/MCRF4XX check value, least significant byte first */
	memcpy(r+7,"123456789",9);
	r[16]=0x91; r[17]=0x6f;
	assert(ft_crc(r+7,9)==0x6f91 && !ft_check(r,9));
	r[16]^=1;
	assert(ft_check(r,9)==-2);
	r[3]=0x20;
	assert(ft_check(r,9)==-1);
	r[3]=0x80;
	assert(ft_check(r,9)==-1);
	assert(ft_check(r,0)==-1 && ft_check(r,FRAME+1)==-1);
	assert(ft_decode(b,FRAME-1,&f)<0);
	assert(!ft_decode(b,FRAME,&f) && !f.mask);
	b[1]=1; b[2]=0x40; b[4]=0x30;
	b[8]=0x84; b[9]=0xec; b[10]=0x9a; b[11]=0xf0;
	assert(!ft_decode(b,FRAME,&f) && f.mask==512);
	assert(f.p[9].x==1259 && f.p[9].y==2799);
	b[9]++; assert(ft_decode(b,FRAME,&f)<0);
	b[9]--; b[11]++; assert(ft_decode(b,FRAME,&f)<0);
	b[10]=0xf0; assert(ft_decode(b,FRAME,&f)<0);
	memset(b,0,sizeof(b)); b[1]=0x2a;
	for(i=0;i<CONTACTS;i++) {
		b[4+8*i]=0x81; b[5+8*i]=i; b[6+8*i]=i<<4;
		b[7+8*i]=i+1;
	}
	assert(!ft_decode(b,FRAME,&f) && f.mask==1023);
	for(i=0;i<CONTACTS;i++)
		assert(f.p[i].x==256+i && f.p[i].y==1+i);
	b[1]=0x2b; assert(ft_decode(b,FRAME,&f)<0);
	b[1]=0x12; assert(ft_decode(b,FRAME,&f)<0);
	b[1]=0x22; b[6]=0x10; assert(ft_decode(b,FRAME,&f)<0);
	b[6]=0xa0; assert(ft_decode(b,FRAME,&f)<0);
	b[6]=0; b[4]=0xc0; assert(ft_decode(b,FRAME,&f)<0);
	b[4]=0x40; assert(!ft_decode(b,FRAME,&f) && f.mask==2);
	b[12]=0x40; assert(!ft_decode(b,FRAME,&f) && !f.mask);
	memset(b,255,sizeof(b));
	assert(ft_decode(b,FRAME,&f)==FT_INIT && !f.mask);
	b[4]=0; assert(ft_decode(b,FRAME,&f)==FT_TYPE);
	b[1]=0x20; assert(ft_decode(b,FRAME,&f)==FT_COUNT);
	b[1]=0x21; assert(ft_decode(b,FRAME,&f)==FT_ID);
	b[6]=0; b[4]=15; assert(ft_decode(b,FRAME,&f)==FT_XY);
	puts("PASS FW init, type, count, ID and coordinates");
	puts("PASS CRC, SPI status, legacy, v2, 10 contacts, edges, bad IDs, release");
	return 0;
}
