/* HisionArch RV64IM machine-mode port for the RT-Thread scheduler. */
#include "board.h"

volatile rt_ubase_t rt_interrupt_from_thread;
volatile rt_ubase_t rt_interrupt_to_thread;
volatile rt_ubase_t rt_thread_switch_interrupt_flag;
extern char __global_pointer$[];

_Static_assert(sizeof(struct hision_context) == 272, "assembly context size");
_Static_assert(sizeof(rt_ubase_t) == 8, "RV64 requires 64-bit RT base types");

rt_uint8_t *rt_hw_stack_init(void *entry, void *parameter,
                            rt_uint8_t *stack_addr, void *exit)
{
    rt_ubase_t top = RT_ALIGN_DOWN((rt_ubase_t)stack_addr + sizeof(rt_ubase_t), 16);
    struct hision_context *frame = (void *)(top - sizeof(*frame));
    rt_memset(frame, 0, sizeof(*frame));
    frame->x[1] = (rt_ubase_t)exit;
    frame->x[2] = top;
    frame->x[3] = (rt_ubase_t)__global_pointer$;
    frame->x[10] = (rt_ubase_t)parameter;
    frame->epc = (rt_ubase_t)entry;
    frame->status = 0x1880; /* MPP=M, MPIE=1; MIE set by the first mret. */
    return (rt_uint8_t *)frame;
}

void rt_hw_context_switch_interrupt(rt_ubase_t from, rt_ubase_t to)
{
    if (!rt_thread_switch_interrupt_flag)
        rt_interrupt_from_thread = from;
    rt_interrupt_to_thread = to;
    rt_thread_switch_interrupt_flag = 1;
}

struct hision_context *hision_trap_handler(struct hision_context *frame)
{
    rt_ubase_t cause, value;
    __asm__ volatile("csrr %0, mcause" : "=r"(cause));
    if (cause != (((rt_ubase_t)1 << 63) | 7))
    {
        __asm__ volatile("csrr %0, mtval" : "=r"(value));
        rt_kprintf("RTTHREAD TRAP cause=0x%lx epc=0x%lx tval=0x%lx\n",
                   cause, frame->epc, value);
        hision_panic("unexpected trap");
    }
    rt_interrupt_enter();
    hision_tick_interrupt();
    rt_interrupt_leave();
    if (rt_thread_switch_interrupt_flag)
    {
        *(rt_ubase_t *)rt_interrupt_from_thread = (rt_ubase_t)frame;
        frame = (void *)*(rt_ubase_t *)rt_interrupt_to_thread;
        rt_thread_switch_interrupt_flag = 0;
    }
    return frame;
}

void rt_hw_cpu_shutdown(void)
{
    hision_panic("CPU shutdown");
}
