/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef METROID_OBSERVE_H
#define METROID_OBSERVE_H
#include <linux/types.h>
void metroid_event(u32 raw);
void metroid_setup(u32 type, u32 request, u32 value, u32 length);
void metroid_data(u32 direction, u32 bytes);
void metroid_start(int ret);
#endif
