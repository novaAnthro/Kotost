// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include "tsens-sample.h"
int main(void)
{
	const unsigned v = 1u << 21;
	int temp = 123;
	for (unsigned i=0; i<4096; ++i) {
		int c = i>=2048 ? (int)i-4096 : (int)i;
		assert(!decode_tm(i,&temp));
		assert(decode_tm(i|v,&temp)==(c>=-400));
		if (c>=-400) assert(temp==c*100);
	}
	struct mon_pair t=mon_decode(v|354,v|699);
	assert(t.valid==3 && t.mc[0]==35400 && t.high==69900);
	assert(mon_check(t,19999,19000)==MON_OK);
	assert(mon_check(t,20000,0)==MON_TIMEOUT);
	t=mon_decode(v|700,0);
	assert(t.valid==1 && mon_check(t,1,0)==MON_HOT);
	t=mon_decode(~0u,v|701);
	assert(t.valid==2 && mon_check(t,20000,8000)==MON_HOT);
	t=mon_decode(0,~0u);
	assert(!t.valid && mon_check(t,7999,7999)==MON_OK);
	assert(mon_check(t,8000,8000)==MON_MISSING);
	t=mon_decode(v|340,0);
	assert(mon_check(t,19000,7999)==MON_OK);
	assert(mon_check(t,19000,8000)==MON_MISSING);
	puts("PASS TSENS 4096 codes, VALID, negative, invalid bus, either channel hot, 8s missing and 20s limit");
}
