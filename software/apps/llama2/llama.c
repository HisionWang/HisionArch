/* Adapted from Andrej Karpathy's llama2.c, MIT; see vendor/LICENSE.
 * Keep FP32 operation order and greedy decoding of the pinned reference. */
#include "llama.h"

static struct {
    float x[DIM], xb[DIM], xb2[DIM], hb[HIDDEN], hb2[HIDDEN], q[DIM];
    float att[CONTEXT], logits[VOCAB];
    float key[LAYERS * CONTEXT * DIM], value[LAYERS * CONTEXT * DIM];
} state;

static int span(size_t size, uint32_t offset, size_t bytes, unsigned alignment) {
    return offset >= sizeof(LlamaAssets) && offset % alignment == 0 &&
           offset <= size && bytes <= size - offset;
}
int llama_init(Llama *m, const void *data, size_t size) {
    if (size < sizeof(LlamaAssets) || (uintptr_t)data % 16) return -1;
    const LlamaAssets *h = data;
    if (h->magic != 0x32414d4c || h->version != 2 || h->bytes != size ||
        h->model_bytes != 60816028 || h->reserved0 || h->reserved1 || h->reserved2 ||
        !h->max_token_length || h->max_token_length > 128 ||
        h->token_count < 1 || h->token_count >= h->steps || h->steps > CONTEXT ||
        !span(size,h->model,h->model_bytes,4) ||
        !span(size,h->offsets,VOCAB*4,4) ||
        !span(size,h->strings,h->strings_bytes,1) ||
        !span(size,h->rope,CONTEXT*HEAD_SIZE*4,4) ||
        !span(size,h->scores,VOCAB*4,4) || !span(size,h->sorted,VOCAB*4,4) ||
        !span(size,h->tokens,(size_t)h->token_count*4,4) ||
        h->prompt_bytes < 1 || h->prompt_bytes > PROMPT_BYTES+1 ||
        !span(size,h->prompt,h->prompt_bytes,1)) return -1;
    const unsigned char *base = data;
    const int32_t *cfg = (const int32_t *)(base + h->model);
    const int32_t expected[] = {DIM,HIDDEN,LAYERS,HEADS,HEADS,VOCAB,CONTEXT};
    for (unsigned i=0; i<7; ++i) if (cfg[i] != expected[i]) return -1;
    m->header = h;
    const float *p = (const float *)(cfg + 7);
    m->embedding=p; p += VOCAB*DIM;
    m->rms_att=p; p += LAYERS*DIM;
    m->wq=p; p += LAYERS*DIM*DIM;
    m->wk=p; p += LAYERS*DIM*DIM;
    m->wv=p; p += LAYERS*DIM*DIM;
    m->wo=p; p += LAYERS*DIM*DIM;
    m->rms_ffn=p; p += LAYERS*DIM;
    m->w1=p; p += LAYERS*DIM*HIDDEN;
    m->w2=p; p += LAYERS*HIDDEN*DIM;
    m->w3=p; p += LAYERS*DIM*HIDDEN;
    m->rms_final=p;
    m->rope=(const float *)(base+h->rope);
    m->tokens=(const uint32_t *)(base+h->tokens);
    m->offsets=(const uint32_t *)(base+h->offsets);
    m->strings=(const char *)(base+h->strings);
    m->prompt=(const char *)(base+h->prompt);
    m->scores=(const float *)(base+h->scores);
    m->sorted=(const uint32_t *)(base+h->sorted);
    if (m->prompt[h->prompt_bytes-1] || m->tokens[0] != 1) return -1;
    for (unsigned i=0; i<h->token_count; ++i) if (m->tokens[i] >= VOCAB) return -1;
    for (unsigned i=0; i<VOCAB; ++i) {
        uint32_t begin=m->offsets[i];
        uint32_t end=i+1<VOCAB ? m->offsets[i+1] : h->strings_bytes;
        if (begin >= end || end > h->strings_bytes || m->strings[end-1] ||
            end-begin > h->max_token_length+1) return -1;
        if (!(i%32)) console_poll();
    }
    for (unsigned i=0; i<VOCAB; ++i) {
        if (m->sorted[i]>=VOCAB || (i && strcmp(m->strings+m->offsets[m->sorted[i-1]],
                                               m->strings+m->offsets[m->sorted[i]])>=0)) return -1;
        if (!(i%32)) console_poll();
    }
    return 0;
}

static void rmsnorm(float *out, const float *x, const float *weight, int n) {
    float ss=0;
    for (int j=0; j<n; ++j) {
        ss += x[j]*x[j];
        if (!(j%32)) console_poll();
    }
    ss /= n;
    ss += 1e-5f;
    ss = 1.0f / llama_sqrt(ss);
    for (int j=0; j<n; ++j) {
        out[j] = weight[j]*(ss*x[j]);
        if (!(j%32)) console_poll();
    }
}
static void softmax(float *x, int n) {
    float maximum=x[0], sum=0;
    for (int i=1; i<n; ++i) if (x[i]>maximum) maximum=x[i];
    for (int i=0; i<n; ++i) {
        x[i]=llama_exp(x[i]-maximum); sum+=x[i];
        if (!(i%8)) console_poll();
    }
    for (int i=0; i<n; ++i) x[i]/=sum;
}
static void matmul(float *out, const float *x, const float *w, int n, int d) {
    for (int i=0; i<d; ++i) {
        float sum=0;
        for (int j=0; j<n; ++j) {
            if (!(j%32)) { console_poll(); if (console_cancelled()) return; }
            sum += w[i*n+j]*x[j];
        }
        out[i]=sum;
    }
}
const float *llama_forward(Llama *m, int token, unsigned pos) {
    if (token < 0 || token >= VOCAB || pos >= CONTEXT) return NULL;
    float *x=state.x;
    for (int i=0; i<DIM; ++i) x[i]=m->embedding[token*DIM+i];
    for (int l=0; l<LAYERS; ++l) {
        console_poll();
        if (console_cancelled()) return NULL;
        platform_progress(pos,(unsigned)l);
        rmsnorm(state.xb,x,m->rms_att+l*DIM,DIM);
        int loff=l*CONTEXT*DIM;
        float *k=state.key+loff+pos*DIM, *v=state.value+loff+pos*DIM;
        matmul(state.q,state.xb,m->wq+l*DIM*DIM,DIM,DIM);
        if (console_cancelled()) return NULL;
        matmul(k,state.xb,m->wk+l*DIM*DIM,DIM,DIM);
        if (console_cancelled()) return NULL;
        matmul(v,state.xb,m->wv+l*DIM*DIM,DIM,DIM);
        if (console_cancelled()) return NULL;
        for (int i=0; i<DIM; i+=2) {
            const float *rope=m->rope+pos*HEAD_SIZE+i%HEAD_SIZE;
            float qr=state.q[i], qi=state.q[i+1], kr=k[i], ki=k[i+1];
            state.q[i]=qr*rope[0]-qi*rope[1];
            state.q[i+1]=qr*rope[1]+qi*rope[0];
            k[i]=kr*rope[0]-ki*rope[1];
            k[i+1]=kr*rope[1]+ki*rope[0];
        }
        for (int h=0; h<HEADS; ++h) {
            float *q=state.q+h*HEAD_SIZE;
            for (unsigned t=0; t<=pos; ++t) {
                const float *key=state.key+loff+t*DIM+h*HEAD_SIZE;
                float score=0;
                for (int i=0; i<HEAD_SIZE; ++i) score+=q[i]*key[i];
                state.att[t]=score/llama_sqrt((float)HEAD_SIZE);
                console_poll();
                if (console_cancelled()) return NULL;
            }
            softmax(state.att,(int)pos+1);
            float *xb=state.xb+h*HEAD_SIZE;
            for (int i=0; i<HEAD_SIZE; ++i) xb[i]=0;
            for (unsigned t=0; t<=pos; ++t) {
                const float *value=state.value+loff+t*DIM+h*HEAD_SIZE;
                for (int i=0; i<HEAD_SIZE; ++i) xb[i]+=state.att[t]*value[i];
                console_poll();
            }
        }
        matmul(state.xb2,state.xb,m->wo+l*DIM*DIM,DIM,DIM);
        if (console_cancelled()) return NULL;
        for (int i=0; i<DIM; ++i) x[i]+=state.xb2[i];
        rmsnorm(state.xb,x,m->rms_ffn+l*DIM,DIM);
        matmul(state.hb,state.xb,m->w1+l*DIM*HIDDEN,DIM,HIDDEN);
        if (console_cancelled()) return NULL;
        matmul(state.hb2,state.xb,m->w3+l*DIM*HIDDEN,DIM,HIDDEN);
        if (console_cancelled()) return NULL;
        for (int i=0; i<HIDDEN; ++i) {
            float val=state.hb[i];
            val *= 1.0f/(1.0f+llama_exp(-val));
            state.hb[i]=val*state.hb2[i];
            if (!(i%8)) console_poll();
        }
        matmul(state.xb,state.hb,m->w2+l*HIDDEN*DIM,HIDDEN,DIM);
        if (console_cancelled()) return NULL;
        for (int i=0; i<DIM; ++i) x[i]+=state.xb[i];
    }
    platform_progress(pos,LAYERS);
    rmsnorm(x,x,m->rms_final,DIM);
    matmul(state.logits,x,m->embedding,DIM,VOCAB);
    if (console_cancelled()) return NULL;
    return state.logits;
}
int llama_argmax(const float *logits) {
    int best=0;
    for (int i=1; i<VOCAB; ++i) {
        if (logits[i]>logits[best]) best=i;
        if (!(i%32)) console_poll();
    }
    return best;
}
static int hex(char c) {
    if (c>='0' && c<='9') return c-'0';
    if (c>='A' && c<='F') return c-'A'+10;
    if (c>='a' && c<='f') return c-'a'+10;
    return -1;
}
void llama_decode(Llama *m, int previous, int token) {
    if (token<0 || token>=VOCAB) return;
    const char *s=m->strings+m->offsets[token];
    if (previous==1 && *s==' ') ++s;
    size_t n=0;
    while (s[n]) ++n;
    if (n==6 && s[0]=='<' && s[1]=='0' && s[2]=='x' && s[5]=='>' &&
        hex(s[3])>=0 && hex(s[4])>=0) {
        unsigned c=(unsigned)(hex(s[3])*16+hex(s[4]));
        if ((c>=32 && c<=126) || (c>=9 && c<=13)) platform_putchar((char)c);
    } else if (n!=1 || ((unsigned char)*s>=32 && (unsigned char)*s<=126) ||
               (*s>=9 && *s<=13)) platform_puts(s);
}
