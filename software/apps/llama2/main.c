#include "llama.h"
extern const unsigned char llama_assets_start[], llama_assets_end[];

void platform_number(uint64_t value) {
    char buffer[21]; unsigned count=0;
    do { buffer[count++]=(char)('0'+value%10); value/=10; } while(value);
    while(count) platform_putchar(buffer[--count]);
}
static void help(void) {
    platform_puts("Type an English story prompt and press Enter. Empty line uses the default.\n"
                  "/steps N: total forward steps, 2..256 (includes prompt)\n"
                  "/help: help. Ctrl-C: cancel and clear queued input.\n"
                  "Limit: 512 UTF-8 bytes, 8 queued lines. Backspace/Ctrl-U edit input.\n"
                  "Input during generation is queued without echo for the next story.\n");
}
static unsigned parse_steps(const char *s) {
    unsigned n=0;
    if (!*s) return 0;
    while (*s) {
        if (*s<'0' || *s>'9') return 0;
        n=n*10+(unsigned)(*s++-'0');
        if (n>CONTEXT) return 0;
    }
    return n>=2 ? n : 0;
}
static int starts_with(const char *s,const char *prefix) {
    while (*prefix) if (*s++!=*prefix++) return 0;
    return 1;
}
static void generate(Llama *m, const char *prompt, unsigned steps) {
    int tokens[CONTEXT];
    int ntokens=llama_encode(m,prompt,tokens,CONTEXT);
    if (ntokens==-2 || console_cancelled()) return;
    if (ntokens<1) {
        platform_puts("ERROR: prompt exceeds 256 tokens or cannot be encoded; shorten it.\n");
        return;
    }
    if ((unsigned)ntokens>=steps) {
        platform_puts("ERROR: prompt has "); platform_number((unsigned)ntokens);
        platform_puts(" tokens; increase /steps or shorten the prompt.\n");
        return;
    }
    platform_puts("Prompt: "); platform_puts(prompt);
    platform_puts("\nPrompt tokens: "); platform_number((unsigned)ntokens);
    platform_puts(" / total steps: "); platform_number(steps);
    platform_puts("\n--- text ---\n");
    uint64_t begin=platform_cycles();
    int token=tokens[0]; unsigned completed=0;
    /* Every request starts at pos=0. Each layer overwrites KV at the current
     * position before reading 0..pos; old request data is never consumed. */
    for (unsigned pos=0; pos<steps; ++pos) {
        const float *logits=llama_forward(m,token,pos);
        if (!logits || console_cancelled()) break;
        int next=pos+1<(unsigned)ntokens ? tokens[pos+1] : llama_argmax(logits);
        if (console_cancelled()) break;
        ++completed;
        if (next==1) break;
        llama_decode(m,token,next); token=next;
    }
    uint64_t elapsed=platform_cycles()-begin;
    platform_puts(console_cancelled() ? "\n--- cancelled ---\n" : "\n--- done ---\n");
    platform_puts("Forward steps: "); platform_number(completed);
    platform_puts("\nCycles: "); platform_number(elapsed);
    uint32_t hz=platform_clock_hz();
    if (hz) {
        platform_puts("\nElapsed ms (includes UART): ");
        platform_number(elapsed/hz*1000+(elapsed%hz)*1000/hz);
    }
    platform_puts("\n");
    platform_finish(0);
}
int llama_app(void) {
    platform_init();
    platform_puts("HisionArch / stories15M interactive UART (RV64IM software float)\n");
    Llama m;
    if (llama_init(&m,llama_assets_start,(size_t)(llama_assets_end-llama_assets_start))) {
        platform_puts("ERROR: invalid bundle; rebuild assets and reload the complete llama2.bin\n");
        platform_exit(1); return 1;
    }
    unsigned steps=m.header->steps;
    char line[PROMPT_BYTES+1];
    help();
    for (;;) {
        platform_puts("\nllama> ");
        console_echo(1);
        int result;
        do { result=console_line(line); } while (!result);
        console_echo(0);
        if (result==-3) { platform_exit(0); return 0; }
        if (result==-2) { platform_puts("\nCancelled.\n"); continue; }
        if (result==-1) {
            platform_puts("\nINPUT ERROR: overflow, line too long or UART error. Damaged input was dropped; resend after Enter.\n");
            continue;
        }
        if (!strcmp(line,"/help")) { help(); continue; }
        if (!strcmp(line,"/steps")) {
            platform_puts("Total steps: "); platform_number(steps); platform_putchar('\n'); continue;
        }
        if (starts_with(line,"/steps ")) {
            unsigned n=parse_steps(line+7);
            if (n) { steps=n; platform_puts("Total steps: "); platform_number(steps); platform_putchar('\n'); }
            else platform_puts("ERROR: use /steps N with 2 <= N <= 256.\n");
            continue;
        }
        if (line[0]=='/') { platform_puts("Unknown command; use /help.\n"); continue; }
        generate(&m,*line ? line : m.prompt,steps);
        if (console_cancelled()) { console_clear_cancel(); platform_puts("Cancelled.\n"); }
    }
}
int main(void) { return llama_app(); }
