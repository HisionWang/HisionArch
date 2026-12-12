#ifndef HISION_RT_BOARD_H
#define HISION_RT_BOARD_H
#include <rtthread.h>
#include <rthw.h>
#include "soc.h"
struct hision_context { rt_ubase_t x[32], epc, status; };
void hision_board_init(void);
void hision_timer_start(void);
void hision_tick_interrupt(void);
void hision_panic(const char *reason) __attribute__((noreturn));
rt_uint32_t hision_clock_hz(void);
#endif
