#include "llama.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static const unsigned char *input;
static size_t remaining;
static int inject_error;
int platform_rx(void) {
    if (inject_error) { inject_error=0; return -2; }
    if (!remaining) return -1;
    --remaining; return *input++;
}
void platform_puts(const char *s) { (void)s; console_poll(); }
void platform_putchar(char c) { (void)c; console_poll(); }
static void feed(const char *s) {
    input=(const unsigned char *)s; remaining=strlen(s);
    while (remaining) console_poll();
}
static void expect(const char *s) {
    char line[PROMPT_BYTES+1];
    assert(console_line(line)==1 && !strcmp(line,s));
}
int main(void) {
    char out[PROMPT_BYTES+1], longline[PROMPT_BYTES+3];
    console_reset(); console_echo(1);
    feed("hello\r\nworld\n"); expect("hello"); expect("world");
    assert(console_line(out)==0);
    feed("ab\bcd\177e\n"); expect("ace");
    feed("hi猫\177!\n"); expect("hi!");
    feed("erase me\025new\n"); expect("new");
    for (int i=0;i<30;++i) { feed("wrapped\n"); expect("wrapped"); }
    memset(longline,'x',PROMPT_BYTES); longline[PROMPT_BYTES]='\n'; longline[PROMPT_BYTES+1]=0;
    feed(longline); assert(console_line(out)==1 && strlen(out)==PROMPT_BYTES);
    longline[PROMPT_BYTES]='x'; longline[PROMPT_BYTES+1]='\n'; longline[PROMPT_BYTES+2]=0;
    feed(longline); assert(console_line(out)==-1 && console_line(out)==0);
    feed("good\n"); expect("good");
    feed("1\n2\n3\n4\n5\n6\n7\n8\n9\n"); assert(console_line(out)==-1);
    for (int i=1;i<=8;++i) { char s[2]={(char)('0'+i),0}; expect(s); }
    feed("1\n2\n3\n4\n5\n6\n7\n8\npartial\003next\n");
    assert(console_cancelled()); console_clear_cancel(); expect("next");
    assert(console_line(out)==0);
    feed("prefix"); inject_error=1; console_poll(); feed("corrupt\nrecovered\n");
    assert(console_line(out)==-1); expect("recovered");
    assert(console_line(out)==0);
    console_echo(0); feed("queued while generating\r\n"); expect("queued while generating");
    puts("PASS: console editing, CRLF, queue wrap/full, long lines, UART loss and Ctrl-C");
    return 0;
}
