// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef uint32_t u32;
#include "metroid-events.h"
int main(void)
{
	struct metroid_stats s = {0};
	metroid_count_event(&s, 0x101); /* reset */
	metroid_count_event(&s, 0x201); /* connect done */
	metroid_count_event(&s, 0x01); /* disconnect */
	metroid_count_event(&s, 0x03); /* vendor event */
	assert(s.total==4 && s.reset==1 && s.connect==1 && s.disconnect==1);
	assert(!s.invalid && !s.zero);
	metroid_count_event(&s, 0);
	metroid_count_event(&s, 0x1002);
	assert(s.first_bad==0 && s.invalid==2 && s.zero==1 && s.last==0x1002);
	metroid_count_event(&s, 0x40); /* EP0 OUT complete */
	metroid_count_event(&s, 0x42); /* EP0 IN complete */
	metroid_count_event(&s, 0x44); /* EP1 OUT complete */
	metroid_count_event(&s, 0xc2); /* EP0 IN not ready */
	assert(s.done==2 && s.total==10);
	metroid_count_setup(&s, 0x80, 6, 0x100, 18);
	assert(s.request==0x8006 && s.value==0x100 && s.length==18 && s.desc==1);
	metroid_count_setup(&s, 0, 5, 17, 0);
	metroid_count_setup(&s, 0, 9, 1, 0);
	metroid_count_setup(&s, 0x40, 5, 1, 0);
	metroid_count_setup(&s, 0xc0, 6, 1, 0);
	assert(s.setup==5 && s.desc==1 && s.addr==1 && s.cfg==1);
	metroid_count_start(&s, 0);
	metroid_count_start(&s, -110);
	assert(s.submit==1 && s.errors==1);
	s=(struct metroid_stats){0};
	for (unsigned ep=0;ep<32;ep++)
		for (unsigned type=0;type<16;type++)
			metroid_count_event(&s,0x1000|(ep<<1)|(type<<6));
	assert(s.total==512 && s.invalid==32 && !s.zero && s.first_bad==0x1000 && s.done==2);
	puts("PASS Metroid events: 512 physical EP/type pairs, zero words, reset, setup, descriptors, address, config, submit and completion");
}
