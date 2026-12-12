/* Host-only asset preparation. Use the pinned reference tokenizer and libm;
 * the default prompt is a reference for the board's runtime tokenizer. */
#define TESTING
#include "../vendor/run.c"
#include <stdint.h>

static void put_u32(FILE *f, uint32_t v) {
    unsigned char b[4] = {v, v >> 8, v >> 16, v >> 24};
    if (fwrite(b, 1, 4, f) != 4) exit(1);
}
static void put_f32(FILE *f, float v) {
    uint32_t bits;
    memcpy(&bits, &v, 4);
    put_u32(f, bits);
}
int main(int argc, char **argv) {
    if (argc != 5) return 1; /* tokenizer prompt output steps */
    int steps = atoi(argv[4]);
    if (steps < 1 || steps > 256 || strlen(argv[2]) > 512) return 1;
    Tokenizer t;
    build_tokenizer(&t, argv[1], 32000);
    int *tokens = malloc((strlen(argv[2]) + 3) * sizeof(int));
    int count = 0;
    encode(&t, argv[2], 1, 0, tokens, &count);
    if (count < 1 || count >= steps) {
        fprintf(stderr, "STEPS must exceed prompt token count (%d); max 256\n", count);
        return 1;
    }
    FILE *out = fopen(argv[3], "wb");
    if (!out) return 1;
    put_u32(out, count);
    for (int i = 0; i < count; ++i) {
        if (tokens[i] < 0 || tokens[i] >= 32000) return 1;
        put_u32(out, tokens[i]);
    }
    /* Match run.c's float operations exactly, using host powf/cosf/sinf. */
    for (int pos = 0; pos < 256; ++pos) {
        for (int i = 0; i < 48; i += 2) {
            float freq = 1.0f / powf(10000.0f, i / 48.0f);
            float angle = pos * freq;
            put_f32(out, cosf(angle));
            put_f32(out, sinf(angle));
        }
    }
    if (fclose(out)) return 1;
    free(tokens);
    free_tokenizer(&t);
    return 0;
}
