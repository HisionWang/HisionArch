/* Cooperative UART receive service. Called in the compute loops and TX waits;
 * no interrupt wiring or hardware change is required. */
#include "llama.h"
enum { QUEUE_LINES=8 };
static char queue[QUEUE_LINES][PROMPT_BYTES+1], edit[PROMPT_BYTES+1];
static unsigned head, tail, count, used;
static int dropping, lost, cancelled, eof_seen, echo_enabled, in_poll, after_cr;

void console_reset(void) {
    head=tail=count=used=0;
    dropping=lost=cancelled=eof_seen=echo_enabled=in_poll=after_cr=0;
}
int console_cancelled(void) { return cancelled; }
void console_clear_cancel(void) { cancelled=0; }
void console_echo(int enabled) { echo_enabled=enabled; }
static void erase_one(void) {
    if (!used) return;
    --used;
    while (used && ((unsigned char)edit[used]&0xc0)==0x80) --used;
    if (echo_enabled) platform_puts("\b \b");
}
void console_poll(void) {
    if (in_poll) return;
    in_poll=1;
    for (unsigned n=0; n<64; ++n) {
        int c=platform_rx();
        if (c==-1) break;
        if (c==-3) { eof_seen=1; break; }
        if (c==-2) { used=0; dropping=1; lost=1; continue; }
        if (c==3) {
            cancelled=1; head=tail=count=used=0; dropping=0; after_cr=0;
            continue;
        }
        if (c=='\n' && after_cr) { after_cr=0; continue; }
        after_cr=(c=='\r');
        if (c=='\r' || c=='\n') {
            if (echo_enabled) platform_putchar('\n');
            if (!dropping && count<QUEUE_LINES) {
                edit[used]=0;
                memcpy(queue[tail],edit,used+1);
                tail=(tail+1)%QUEUE_LINES; ++count;
            } else lost=1;
            used=0; dropping=0;
            continue;
        }
        if (dropping) continue;
        if (c==8 || c==127) { erase_one(); continue; }
        if (c==21) {
            used=0;
            if (echo_enabled) platform_puts("^U\nllama> ");
            continue;
        }
        if (c=='\t') c=' ';
        if (c<32) { dropping=1; used=0; lost=1; continue; }
        if (used==PROMPT_BYTES) { dropping=1; used=0; lost=1; continue; }
        edit[used++]=(char)c;
        if (echo_enabled) platform_putchar((char)c);
    }
    in_poll=0;
}
int console_line(char *out) {
    console_poll();
    if (cancelled) { cancelled=0; return -2; }
    if (lost) { lost=0; return -1; }
    if (count) {
        memcpy(out,queue[head],strlen(queue[head])+1);
        head=(head+1)%QUEUE_LINES; --count;
        return 1;
    }
    if (eof_seen) return -3;
    return 0;
}
