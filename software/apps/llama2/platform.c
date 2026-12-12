#include "llama.h"
#include "soc.h"

/* Status reads clear RX errors (PG142); TX polling must preserve those flags. */
static unsigned rx_errors;
static unsigned uart_status(void) {
    unsigned status=soc_read32(HISION_UART_BASE+HISION_UART_STATUS_OFFSET);
    rx_errors |= status&0xe0;
    return status;
}
void platform_init(void) { console_reset(); rx_errors=0; soc_uart_init(); soc_led_write(1); }
int platform_rx(void) {
    unsigned status=uart_status();
    if (rx_errors) {
        rx_errors=0;
        soc_write32(HISION_UART_BASE+HISION_UART_CONTROL_OFFSET,2);
        return -2;
    }
    if (!(status&1)) return -1;
    return soc_read32(HISION_UART_BASE+HISION_UART_RX_OFFSET)&255;
}
static void transmit(char ch) {
    console_poll();
    while (uart_status()&8) console_poll();
    soc_write32(HISION_UART_BASE+HISION_UART_TX_OFFSET,(unsigned char)ch);
}
void platform_putchar(char ch) {
    if (ch=='\n') transmit('\r');
    transmit(ch);
}
void platform_puts(const char *text) { while (*text) platform_putchar(*text++); }
uint64_t platform_cycles(void) { return soc_cycles(); }
uint32_t platform_clock_hz(void) {
    return soc_read32(HISION_SYSCTRL_BASE+HISION_SYS_CLOCK_HZ_OFFSET);
}
void platform_progress(unsigned pos, unsigned stage) {
    /* Bottom 8 LEDs: layer 0..5 / classifier 6. Upper row: token position+1. */
    soc_led_write(((uint32_t)(pos+1)<<24) | (UINT32_C(1)<<stage));
}
void platform_finish(int error) { soc_led_write(error ? 0xffffffff : 0x183c7e66); }
void platform_exit(int error) { platform_finish(error); for (;;) { console_poll(); } }
void llama_trap(uint64_t cause, uint64_t pc, uint64_t value) {
    platform_puts("\nTRAP mcause="); platform_number(cause);
    platform_puts(" mepc="); platform_number(pc);
    platform_puts(" mtval="); platform_number(value);
    platform_puts("\n");
    platform_finish(1);
    for (;;) { }
}
