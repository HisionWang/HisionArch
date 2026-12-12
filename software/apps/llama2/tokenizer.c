/* Adapted from Andrej Karpathy's llama2.c, MIT; see vendor/LICENSE.
 * Match encode(..., bos=1, eos=0) without allocating a tokenizer heap. */
#include "llama.h"

enum { TOKEN_BYTES = 128 };

/* Count binary-search steps as well as input/merge iterations, so even a
 * long prompt keeps servicing the UART while tokenization is in progress. */
static int service_console(unsigned *work) {
    if ((++*work & 31u) == 0) {
        console_poll();
        if (console_cancelled()) return -2;
    }
    return 0;
}

static int lookup(const Llama *m, const char *piece, unsigned *work) {
    unsigned lo = 0, hi = VOCAB;
    while (lo < hi) {
        if (service_console(work)) return -2;
        unsigned mid = lo + (hi - lo) / 2;
        unsigned id = m->sorted[mid];
        int order = strcmp(piece, m->strings + m->offsets[id]);
        if (order == 0) return (int)id;
        if (order < 0) hi = mid;
        else lo = mid + 1;
    }
    return -1;
}

int llama_encode(Llama *m, const char *text, int *tokens, unsigned capacity) {
    /* Byte fallback may temporarily require one token per input byte. The
     * caller's smaller output capacity is checked only after all BPE merges. */
    int pending[PROMPT_BYTES + 2];
    char piece[2 * TOKEN_BYTES + 1];
    unsigned work = 0, bytes = 0, count = 1, piece_bytes = 0;
    if (!m || !m->header || !m->scores || !m->sorted || !m->strings ||
        !m->offsets || !text || !tokens ||
        !m->header->max_token_length ||
        m->header->max_token_length > TOKEN_BYTES) return -1;

    console_poll();
    if (console_cancelled()) return -2;
    while (text[bytes]) {
        if (bytes == PROMPT_BYTES) return -1;
        ++bytes;
        if (service_console(&work)) return -2;
    }

    pending[0] = 1; /* BOS */
    if (bytes) {
        int id = lookup(m, " ", &work); /* SentencePiece dummy prefix */
        if (id < 0) return id;
        pending[count++] = id;
    }

    /* Preserve the reference's handling of complete codepoints, stray UTF-8
     * continuation bytes and byte fallback, including its four-byte limit. */
    for (unsigned i = 0; i < bytes; ++i) {
        unsigned char ch = (unsigned char)text[i];
        if (service_console(&work)) return -2;
        if ((ch & 0xc0) != 0x80) piece_bytes = 0;
        piece[piece_bytes++] = (char)ch;
        piece[piece_bytes] = '\0';
        if (((unsigned char)text[i + 1] & 0xc0) == 0x80 && piece_bytes < 4)
            continue;

        int id = lookup(m, piece, &work);
        if (id == -2) return -2;
        if (id >= 0) pending[count++] = id;
        else {
            for (unsigned j = 0; j < piece_bytes; ++j)
                pending[count++] = (unsigned char)piece[j] + 3;
        }
        piece_bytes = 0;
    }

    for (;;) {
        float best_score = -1e10f;
        int best_id = -1, best_index = -1;
        if (service_console(&work)) return -2;
        for (unsigned i = 0; i + 1 < count; ++i) {
            unsigned length = 0;
            for (unsigned j = 0; j < 2; ++j) {
                const char *s = m->strings + m->offsets[pending[i + j]];
                unsigned token_bytes = 0;
                while (*s) {
                    if (token_bytes++ == TOKEN_BYTES) return -1;
                    piece[length++] = *s++;
                }
            }
            piece[length] = '\0';
            int id = lookup(m, piece, &work);
            if (id == -2) return -2;
            /* Strict comparison retains the leftmost pair on equal scores. */
            if (id >= 0 && m->scores[id] > best_score) {
                best_score = m->scores[id];
                best_id = id;
                best_index = (int)i;
            }
        }
        if (best_index < 0) break;
        pending[best_index] = best_id;
        for (unsigned i = (unsigned)best_index + 1; i + 1 < count; ++i) {
            pending[i] = pending[i + 1];
            if (service_console(&work)) return -2;
        }
        --count;
    }

    console_poll();
    if (console_cancelled()) return -2;
    if (count > capacity) return -1;
    for (unsigned i = 0; i < count; ++i) tokens[i] = pending[i];
    return (int)count;
}
