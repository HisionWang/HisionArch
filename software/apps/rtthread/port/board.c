#include "board.h"

static rt_uint32_t clock_hz;
static rt_uint64_t tick_cycles;
static rt_uint64_t next_tick;

static rt_uint64_t timer_read(void)
{
    soc_fence();
    rt_uint64_t value = *(volatile rt_uint64_t *)(HISION_SYSCTRL_BASE + HISION_SYS_MTIME_OFFSET);
    soc_fence();
    return value;
}

static void timer_compare(rt_uint64_t value)
{
    soc_fence();
    *(volatile rt_uint64_t *)(HISION_SYSCTRL_BASE + HISION_SYS_MTIMECMP_OFFSET) = value;
    soc_fence();
}

void hision_panic(const char *reason)
{
    rt_hw_interrupt_disable();
    __asm__ volatile("csrw mie, zero");
    soc_puts("RTTHREAD PANIC: ");
    soc_puts(reason);
    soc_puts("\nRTTHREAD_SELFTEST FAIL\n");
    for (;;) __asm__ volatile("nop");
}

static void assertion(const char *expression, const char *function, rt_size_t line)
{
    rt_kprintf("assert %s in %s:%lu\n", expression, function, line);
    hision_panic("kernel assertion");
}

void hision_board_init(void)
{
    soc_uart_init();
    soc_led_write(0);
    rt_assert_set_hook(assertion);
    clock_hz = soc_read32(HISION_SYSCTRL_BASE + HISION_SYS_CLOCK_HZ_OFFSET);
    if (clock_hz < RT_TICK_PER_SECOND || clock_hz % RT_TICK_PER_SECOND)
        hision_panic("invalid SYSCTRL clock frequency");
    tick_cycles = clock_hz / RT_TICK_PER_SECOND;
    timer_compare(~(rt_uint64_t)0);
}

rt_uint32_t hision_clock_hz(void) { return clock_hz; }

void hision_timer_start(void)
{
    next_tick = timer_read() + tick_cycles;
    timer_compare(next_tick);
    __asm__ volatile("csrs mie, %0" :: "r"((rt_ubase_t)1 << 7) : "memory");
}

void hision_tick_interrupt(void)
{
    /* Advance from the previous deadline, preserving time after a delayed IRQ.
     * MIE remains clear throughout this non-nested handler. The scheduler may
     * request several switches; only the final destination is restored. */
    do
    {
        next_tick += tick_cycles;
        timer_compare(next_tick);
        rt_tick_increase();
    } while ((rt_int64_t)(timer_read() - next_tick) >= 0);
}

void rt_hw_console_output(const char *text) { soc_puts(text); }

/* Use a stack-local buffer: upstream's default weak implementation shares a
 * static buffer between threads. Serialize the UART transfer only. */
int rt_kprintf(const char *fmt, ...)
{
    char buffer[RT_CONSOLEBUF_SIZE];
    va_list args;
    va_start(args, fmt);
    int length = rt_vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    rt_base_t level = rt_hw_interrupt_disable();
    soc_puts(buffer);
    rt_hw_interrupt_enable(level);
    return length;
}
