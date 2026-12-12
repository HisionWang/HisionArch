#ifndef HISION_LLAMA_H
#define HISION_LLAMA_H
#include <stddef.h>
#include <stdint.h>
/* Freestanding helpers supplied by software/runtime/minilibc.c. */
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);

/* This application intentionally targets the pinned 15M checkpoint. */
enum { DIM=288, HIDDEN=768, LAYERS=6, HEADS=6, HEAD_SIZE=48,
       VOCAB=32000, CONTEXT=256, PROMPT_BYTES=512 };
typedef struct {
    uint32_t magic, version, bytes, model, model_bytes, offsets, strings,
             strings_bytes, rope, tokens, token_count, steps, prompt,
             prompt_bytes, scores, sorted, max_token_length, reserved0,
             reserved1, reserved2;
} LlamaAssets;
typedef struct {
    const LlamaAssets *header;
    const float *embedding, *rms_att, *wq, *wk, *wv, *wo, *rms_ffn,
                *w1, *w2, *w3, *rms_final, *rope, *scores;
    const uint32_t *offsets, *tokens, *sorted;
    const char *strings, *prompt;
} Llama;
int llama_init(Llama *m, const void *data, size_t size);
int llama_encode(Llama *m, const char *text, int *tokens, unsigned capacity);
const float *llama_forward(Llama *m, int token, unsigned pos);
int llama_argmax(const float *logits);
void llama_decode(Llama *m, int previous, int token);
float llama_exp(float x);
float llama_sqrt(float x);
void platform_puts(const char *text);
void platform_putchar(char ch);
void platform_progress(unsigned pos, unsigned stage);
void platform_number(uint64_t value);
uint64_t platform_cycles(void);
uint32_t platform_clock_hz(void);
void platform_init(void);
void platform_finish(int error);
/* RX returns a byte, -1 if empty, -2 on data loss, -3 on host-test EOF. */
int platform_rx(void);
void platform_exit(int error);
void console_poll(void);
int console_cancelled(void);
void console_clear_cancel(void);
void console_echo(int enabled);
/* 1=line, 0=empty, -1=dropped input, -2=Ctrl-C, -3=host-test EOF. */
int console_line(char *out);
void console_reset(void);
int llama_app(void);
#endif
