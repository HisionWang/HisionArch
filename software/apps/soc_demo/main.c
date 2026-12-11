#include "soc.h"

/* Four rows of eight LEDs, in board.txt order:
 * row 0 = LED1..LED8, row 3 = LED25..LED32; bit 0 is LED1.
 * A 1 means lit; soc_led_write handles the board's electrical polarity.
 *
 * .##..##.
 * .######.
 * ..####..
 * ...##...
 */
static const uint8_t heart_rows[4] = {0x66, 0x7e, 0x3c, 0x18};

int main(void) {
    uint32_t heart_mask = 0;
    for (unsigned row = 0; row < 4; ++row) {
        heart_mask |= (uint32_t)heart_rows[row] << (row * 8);
    }
    /* Show the picture before printing, so it is visible immediately. */
    soc_led_write(heart_mask);
    soc_uart_init();
    soc_puts("HisionArch / miniXiangShan CPU SoC\n");
    soc_puts("DDR boot via JTAG. UART echo ready; 4x8 LED heart blinks every 0.5 s.\n");
    uint32_t clock_hz = soc_read32(HISION_SYSCTRL_BASE + HISION_SYS_CLOCK_HZ_OFFSET);
    uint64_t interval = clock_hz / 2;
    if (!interval) interval = 1;
    uint64_t previous = soc_cycles();
    unsigned heart_on = 1;
    for (;;) {
        int ch = soc_getchar_nonblock();
        if (ch >= 0) soc_putchar((char)ch);
        uint64_t now = soc_cycles();
        if (now - previous >= interval) {
            previous = now;
            heart_on ^= 1;
            soc_led_write(heart_on ? heart_mask : 0);
        }
    }
}
