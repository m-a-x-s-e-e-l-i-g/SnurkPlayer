/* CE services for the single-thread, decode-only FFmpeg build. */
typedef unsigned U;
extern volatile U imports[];
void free(void *p){if(p)((void(*)(void*))imports[33])(p);}
void *realloc(void *p,U n){return ((void*(*)(void*,U))imports[34])(p,n);}
void abort(void){
    ((void(*)(U))imports[35])(1); /* ExitThread, no other player threads */
    __builtin_trap();
}
/* Preserve all o32 variadic arguments when forwarding to coredll. */
#define FORWARD(name,offset) __asm__(".text\n.set push\n.set noreorder\n.globl " #name "\n" #name ":\n" \
    "lui $25,%hi(imports+" #offset ")\nlw $25,%lo(imports+" #offset ")($25)\nnop\njr $25\nnop\n.set pop\n")
FORWARD(sscanf,144);
FORWARD(snprintf,148);
FORWARD(vsnprintf,152);
FORWARD(strtod,156);
FORWARD(strtol,160);
FORWARD(strtoul,164);
extern U strtoul(const char*,char**,int);
/* Only used by optional channel-layout strings. This player supplies
   binary AudioSpecificConfig with one or two channels. */
unsigned long long strtoull(const char *s,char **end,int base){return strtoul(s,end,base);}
static int err;
int *__errno_location(void){return &err;}
int strerror_r(int e,char *p,U n){(void)e;if(n)*p=0;return -1;}
void __wrap_av_log(void *p,int level,const char *fmt,...){(void)p;(void)level;(void)fmt;}
void __wrap_av_log_once(void *p,int a,int b,int *state,const char *fmt,...){
    (void)p;(void)a;(void)b;(void)state;(void)fmt;
}
void __wrap_av_vlog(void *p,int level,const char *fmt,void *args){(void)p;(void)level;(void)fmt;(void)args;}
int __wrap_av_log_get_level(void){return -8;}
void __wrap_avpriv_request_sample(void *p,const char *fmt,...){(void)p;(void)fmt;}
void __wrap_avpriv_report_missing_feature(void *p,const char *fmt,...){(void)p;(void)fmt;}
/* No textual time options or random colors are used for decoding. */
int __wrap_av_parse_time(long long *val,const char *s,int duration){
    (void)val;(void)s;(void)duration;return -22;
}
U __wrap_av_get_random_seed(void){return ((U(*)(void))imports[6])();}
