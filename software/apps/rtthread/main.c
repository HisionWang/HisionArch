#include "board.h"

#define STACK_SIZE 4096
static struct rt_thread shell_thread, worker_threads[2], heartbeat_thread;
static rt_uint8_t shell_stack[STACK_SIZE] ALIGN(16);
static rt_uint8_t worker_stacks[2][STACK_SIZE] ALIGN(16);
static rt_uint8_t heartbeat_stack[2048] ALIGN(16);
static struct rt_semaphore worker_start[2], worker_done, timer_done;
static struct rt_timer test_timer;
static volatile rt_ubase_t busy_active;
static volatile rt_ubase_t busy_count[2], register_fail[2];
static volatile rt_uint32_t timer_fired, timer_in_irq, heartbeat_count;
static rt_ubase_t worker_args[2][3];
extern void hision_register_stress(rt_ubase_t *args, rt_ubase_t seed);

static void require(int success, const char *message)
{
    if (!success) hision_panic(message);
}

static void worker_entry(void *parameter)
{
    rt_ubase_t index = (rt_ubase_t)parameter;
    for (;;)
    {
        require(rt_sem_take(&worker_start[index], RT_WAITING_FOREVER) == RT_EOK, "worker wait");
        /* This loop makes no kernel calls. Both workers running proves timer
         * preemption/time slicing; its assembly also checks live registers. */
        hision_register_stress(worker_args[index], 0x12340000 + index * 0x10000);
        require(rt_sem_release(&worker_done) == RT_EOK, "worker completion");
    }
}

static void timer_callback(void *parameter)
{
    (void)parameter;
    timer_fired++;
    timer_in_irq = rt_interrupt_get_nest();
    rt_sem_release(&timer_done);
}

static void heartbeat_entry(void *parameter)
{
    (void)parameter;
    for (;;)
    {
        soc_led_write((++heartbeat_count & 1) ? 1 : 0);
        rt_thread_delay(RT_TICK_PER_SECOND / 2);
    }
}

static void run_selftest(void)
{
    rt_tick_t start;
    rt_ubase_t count0, count1;
    rt_kprintf("RTTHREAD_SELFTEST BEGIN\n");
    /* A cold BSP boot arms the first timer interval before first-thread mret. */
    busy_count[0] = busy_count[1] = 0;
    register_fail[0] = register_fail[1] = 0;
    busy_active = 1;
    start = rt_tick_get();
    require(rt_sem_take(&worker_done, 0) == -RT_ETIMEOUT, "worker_done not empty");
    require(rt_sem_take(&timer_done, 0) == -RT_ETIMEOUT, "timer_done not empty");
    require(rt_sem_release(&worker_start[0]) == RT_EOK, "start worker 0");
    require(rt_sem_release(&worker_start[1]) == RT_EOK, "start worker 1");
    require(rt_thread_delay(12) == RT_EOK, "delay");
    busy_active = 0;
    require(rt_sem_take(&worker_done, 10) == RT_EOK, "worker 0 timed completion");
    require(rt_sem_take(&worker_done, 10) == RT_EOK, "worker 1 timed completion");
    count0 = busy_count[0];
    count1 = busy_count[1];
    require((rt_tick_t)(rt_tick_get() - start) >= 12, "tick/delay did not advance");
    require(count0 && count1, "timer preemption/time slicing");
    require(!register_fail[0] && !register_fail[1], "register context corrupted");
    rt_kprintf("CHECK preemption/context PASS count0=%lu count1=%lu\n", count0, count1);

    start = rt_tick_get();
    require(rt_sem_take(&timer_done, 3) == -RT_ETIMEOUT, "semaphore timeout result");
    require((rt_tick_t)(rt_tick_get() - start) >= 3, "semaphore timeout timing");
    rt_kprintf("CHECK semaphore timeout PASS\n");
    timer_fired = timer_in_irq = 0;
    start = rt_tick_get();
    require(rt_timer_start(&test_timer) == RT_EOK, "start soft timer");
    require(rt_sem_take(&timer_done, 20) == RT_EOK, "soft timer semaphore wakeup");
    require(timer_fired == 1 && timer_in_irq == 0, "soft timer thread context");
    require((rt_tick_t)(rt_tick_get() - start) >= 4, "soft timer deadline");
    rt_kprintf("CHECK soft timer / semaphore wakeup PASS\n");
    rt_kprintf("RTTHREAD_SELFTEST PASS\n");
}

static void print_threads(void)
{
    struct rt_thread *threads[] = { &shell_thread, &worker_threads[0], &worker_threads[1], &heartbeat_thread };
    rt_kprintf("name             priority state remaining-slice\n");
    for (unsigned i = 0; i < sizeof(threads) / sizeof(threads[0]); ++i)
        rt_kprintf("%-16s %8d %5d %lu\n", threads[i]->name,
                   threads[i]->current_priority, threads[i]->stat & RT_THREAD_STAT_MASK,
                   (rt_ubase_t)threads[i]->remaining_tick);
    rt_kprintf("state: 1=ready 2=suspended 3=running 4=closed; application threads listed\n");
}

static void command(const char *line)
{
    if (!rt_strcmp(line, "help"))
        rt_kprintf("help  ps  tick  test  led 0  led 1\n");
    else if (!rt_strcmp(line, "ps")) print_threads();
    else if (!rt_strcmp(line, "tick"))
        rt_kprintf("tick=%lu frequency=%u Hz heartbeat=%u\n", (rt_ubase_t)rt_tick_get(), RT_TICK_PER_SECOND, heartbeat_count);
    else if (!rt_strcmp(line, "test")) run_selftest();
    else if (!rt_strcmp(line, "led 0")) soc_led_write(0);
    else if (!rt_strcmp(line, "led 1")) soc_led_write(1);
    else if (*line) rt_kprintf("unknown command: %s (type help)\n", line);
}

static void shell_entry(void *parameter)
{
    (void)parameter;
    char line[64];
    unsigned used = 0;
    int after_cr = 0;
    run_selftest();
    rt_kprintf("Hision RT-Thread shell (type help)\nrt-thread> ");
    for (;;)
    {
        int ch = soc_getchar_nonblock();
        if (ch < 0) { rt_thread_delay(1); continue; }
        if (ch == '\n' && after_cr) { after_cr = 0; continue; }
        after_cr = ch == '\r';
        if (ch == '\r' || ch == '\n')
        {
            soc_puts("\n");
            line[used] = 0;
            command(line);
            used = 0;
            soc_puts("rt-thread> ");
        }
        else if (ch == 8 || ch == 127)
        {
            if (used) { used--; soc_puts("\b \b"); }
        }
        else if (ch >= 32 && ch <= 126 && used + 1 < sizeof(line))
        {
            line[used++] = (char)ch;
            soc_putchar((char)ch);
        }
    }
}

int main(void)
{
    hision_board_init();
    rt_show_version();
    rt_kprintf("HisionArch RT-Thread: RV64IM M-mode, clock=%u Hz, tick=%u Hz\n", hision_clock_hz(), RT_TICK_PER_SECOND);
    rt_system_timer_init();
    rt_system_scheduler_init();
    require(rt_sem_init(&worker_done, "worker_done", 0, RT_IPC_FLAG_FIFO) == RT_EOK, "init done semaphore");
    require(rt_sem_init(&timer_done, "timer_done", 0, RT_IPC_FLAG_FIFO) == RT_EOK, "init timer semaphore");
    rt_timer_init(&test_timer, "selftest_timer", timer_callback, RT_NULL, 4,
                  RT_TIMER_FLAG_ONE_SHOT | RT_TIMER_FLAG_SOFT_TIMER);
    for (rt_ubase_t i = 0; i < 2; ++i)
    {
        worker_args[i][0] = (rt_ubase_t)&busy_active;
        worker_args[i][1] = (rt_ubase_t)&busy_count[i];
        worker_args[i][2] = (rt_ubase_t)&register_fail[i];
        require(rt_sem_init(&worker_start[i], i ? "start1" : "start0", 0, RT_IPC_FLAG_FIFO) == RT_EOK, "init worker semaphore");
        require(rt_thread_init(&worker_threads[i], i ? "busy1" : "busy0", worker_entry,
                               (void *)i, worker_stacks[i], STACK_SIZE, 12, 2) == RT_EOK, "init worker");
        require(rt_thread_startup(&worker_threads[i]) == RT_EOK, "start worker");
    }
    require(rt_thread_init(&heartbeat_thread, "heartbeat", heartbeat_entry, RT_NULL,
                           heartbeat_stack, sizeof(heartbeat_stack), 20, 2) == RT_EOK, "init heartbeat");
    require(rt_thread_startup(&heartbeat_thread) == RT_EOK, "start heartbeat");
    require(rt_thread_init(&shell_thread, "shell", shell_entry, RT_NULL,
                           shell_stack, sizeof(shell_stack), 8, 2) == RT_EOK, "init shell");
    require(rt_thread_startup(&shell_thread) == RT_EOK, "start shell");
    /* Start the upstream software-timer service after all application objects
     * exist; its worker will sleep until the first soft timer is armed. */
    rt_system_timer_thread_init();
    rt_thread_idle_init();
    hision_timer_start();
    rt_system_scheduler_start();
    hision_panic("scheduler returned");
}
