#define TESTING
#include "../vendor/run.c"
#include "../llama.h"
#include <assert.h>

void platform_progress(unsigned pos, unsigned stage) { (void)pos; (void)stage; }
void platform_puts(const char *text) { fputs(text, stdout); }
void platform_putchar(char ch) { putchar(ch); }
static int cancel_at, poll_count;
void console_poll(void) { ++poll_count; }
int console_cancelled(void) { return cancel_at && poll_count>=cancel_at; }

static void check_tokens(Llama *m,Tokenizer *reference,const char *text) {
    int expected[PROMPT_BYTES+3], actual[PROMPT_BYTES+3], count=0;
    encode(reference,(char *)text,1,0,expected,&count);
    int n=llama_encode(m,text,actual,PROMPT_BYTES+3);
    assert(n==count && !memcmp(expected,actual,(size_t)n*sizeof(int)));
    for (unsigned i=0;i<PROMPT_BYTES+3;++i) actual[i]=-100;
    assert(llama_encode(m,text,actual,(unsigned)count-1)==-1);
    assert(actual[0]==-100);
}

static void check_math(void) {
    uint32_t rng=42;
    float worst=0;
    for (int i=0; i<200000; ++i) {
        rng = rng*1664525u+1013904223u;
        union { uint32_t u; float f; } x={.u=rng & 0x7fffffff};
        if (isfinite(x.f)) assert(llama_sqrt(x.f)==sqrtf(x.f));
        float input=-100.0f+(rng/(float)UINT32_MAX)*188.0f;
        float reference=expf(input), actual=llama_exp(input);
        if (reference>=0x1p-126f) {
            float relative=fabsf(actual/reference-1.0f);
            if (relative>worst) worst=relative;
            assert(relative<2e-6f);
        } else assert(fabsf(actual-reference)<=0x1p-149f);
    }
    assert(llama_sqrt(0)==0 && isinf(llama_exp(INFINITY)) && llama_exp(-INFINITY)==0);
    printf("PASS: math sweep (200000); worst normal exp relative error %.3g\n",worst);
}
int main(int argc, char **argv) {
    if (argc!=4) return 2;
    check_math();
    FILE *f=fopen(argv[1],"rb"); assert(f);
    fseek(f,0,SEEK_END); size_t size=(size_t)ftell(f); rewind(f);
    void *data=malloc(size); assert(data && fread(data,1,size,f)==size); fclose(f);
    Llama m; assert(llama_init(&m,data,size)==0);
    assert(llama_init(&m,data,size-1)!=0);
    LlamaAssets *header=data;
    uint32_t original=header->tokens;
    header->tokens=header->bytes;
    assert(llama_init(&m,data,size)!=0);
    header->tokens=original;
    assert(llama_init(&m,data,size)==0);
    Tokenizer tokenizer;
    build_tokenizer(&tokenizer,argv[3],VOCAB);
    const char *samples[]={"", "Once upon a time", "One day, a little cat", "你好，世界！", "A cat 🐈 and a dog", "  spaces  ", "\xf0\x9f", "\x80\xbf"};
    for (unsigned i=0;i<sizeof(samples)/sizeof(samples[0]);++i) check_tokens(&m,&tokenizer,samples[i]);
    char long_prompt[PROMPT_BYTES+2];
    memset(long_prompt,'a',PROMPT_BYTES); long_prompt[PROMPT_BYTES]=0;
    check_tokens(&m,&tokenizer,long_prompt);
    int scratch[PROMPT_BYTES+3];
    assert(llama_encode(&m,long_prompt,scratch,CONTEXT)>0);
    long_prompt[PROMPT_BYTES]='a'; long_prompt[PROMPT_BYTES+1]=0;
    assert(llama_encode(&m,long_prompt,scratch,PROMPT_BYTES+3)==-1);
    uint32_t rng=42;
    for (int test=0;test<100;++test) {
        unsigned len=(unsigned)test*5%PROMPT_BYTES;
        for (unsigned i=0;i<len;++i) { rng=rng*1664525u+1013904223u; long_prompt[i]=(char)(rng%255+1); }
        long_prompt[len]=0; check_tokens(&m,&tokenizer,long_prompt);
    }
    int count=llama_encode(&m,m.prompt,scratch,PROMPT_BYTES+3);
    assert(count==(int)m.header->token_count);
    for(int i=0;i<count;++i) assert(scratch[i]==(int)m.tokens[i]);
    cancel_at=poll_count+1;
    assert(llama_encode(&m,"cancel",scratch,CONTEXT)==-2); cancel_at=0;
    puts("PASS: runtime BPE matches upstream (UTF-8, boundaries, randomized inputs, cancellation)");
    Transformer reference;
    build_transformer(&reference,argv[2]);
    int token=(int)m.tokens[0];
    float worst=0;
    puts("--- text ---");
    for (unsigned pos=0; pos<m.header->steps; ++pos) {
        float *expected=forward(&reference,token,(int)pos);
        const float *actual=llama_forward(&m,token,pos);
        assert(actual);
        int best=llama_argmax(actual), ref=sample_argmax(expected,VOCAB);
        if (best!=ref) { fprintf(stderr,"argmax differs at pos %u: %d != %d\n",pos,best,ref); return 1; }
        for (int i=0; i<VOCAB; ++i) {
            float error=fabsf(actual[i]-expected[i]);
            assert(isfinite(actual[i]) && error<0.001f);
            if (error>worst) worst=error;
        }
        int next=pos+1<m.header->token_count ? (int)m.tokens[pos+1] : best;
        if(next==1) break;
        llama_decode(&m,token,next); token=next;
    }
    printf("\n--- done ---\nPASS: full logits/greedy tokens; maximum absolute error %.9g\n",worst);
    /* A cancelled request must not contaminate a new request at position 0. */
    cancel_at=poll_count+100;
    assert(llama_forward(&m,1,0)==NULL);
    cancel_at=0;
    for (int run=0;run<2;++run) {
        int ids[PROMPT_BYTES+3];
        int n=llama_encode(&m,run ? "One day, a little cat" : m.prompt,ids,PROMPT_BYTES+3);
        assert(n>0);
        for (int pos=0;pos<n;++pos) {
            float *expected=forward(&reference,ids[pos],pos);
            const float *actual=llama_forward(&m,ids[pos],(unsigned)pos);
            assert(actual && llama_argmax(actual)==sample_argmax(expected,VOCAB));
        }
    }
    puts("PASS: cancellation and independent multi-prompt KV reuse");
    free_tokenizer(&tokenizer); free_transformer(&reference); free(data);
    return 0;
}
