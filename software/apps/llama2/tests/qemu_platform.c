#include "llama.h"
static void write_bytes(const char *text, size_t size) {
    while (size) {
        register long a0 __asm__("a0")=1;
        register const char *a1 __asm__("a1")=text;
        register size_t a2 __asm__("a2")=size;
        register long a7 __asm__("a7")=64;
        __asm__ volatile("ecall" : "+r"(a0) : "r"(a1),"r"(a2),"r"(a7) : "memory");
        if (a0<=0) platform_exit(1);
        text+=a0; size-=(size_t)a0;
    }
}
static unsigned rx_calls;
static long syscall3(long nr,long arg0,long arg1,long arg2) {
    register long a0 __asm__("a0")=arg0;
    register long a1 __asm__("a1")=arg1;
    register long a2 __asm__("a2")=arg2;
    register long a7 __asm__("a7")=nr;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1),"r"(a2),"r"(a7) : "memory");
    return a0;
}
void platform_init(void) {
    console_reset(); rx_calls=0;
    long flags=syscall3(25,0,3,0); /* fcntl(F_GETFL), nonblocking stdin */
    if (flags<0 || syscall3(25,0,4,flags|0x800)<0) platform_exit(1);
}
int platform_rx(void) {
    /* Host-test optimization only: amortize expensive emulated syscalls.
     * Board platform.c always checks the actual FIFO on every poll. */
    if ((rx_calls++ & 1023)!=0) return -1;
    unsigned char ch;
    long n=syscall3(63,0,(long)&ch,1);
    if (n==1) { rx_calls=0; return ch; }
    if (!n) return -3;
    return n==-11 || n==-4 ? -1 : -2;
}
void platform_putchar(char ch) { write_bytes(&ch,1); }
void platform_puts(const char *s) { size_t n=0; while(s[n]) ++n; write_bytes(s,n); }
void platform_progress(unsigned pos, unsigned stage) { (void)pos; (void)stage; }
uint64_t platform_cycles(void) { uint64_t n; __asm__ volatile("rdcycle %0":"=r"(n)); return n; }
uint32_t platform_clock_hz(void) { return 0; } /* QEMU's cycle counter is not 25 MHz. */
void platform_finish(int error) { (void)error; }
void platform_exit(int error) {
    register long a0 __asm__("a0")=error;
    register long a7 __asm__("a7")=93;
    __asm__ volatile("ecall" : : "r"(a0),"r"(a7) : "memory");
    for (;;) { }
}
