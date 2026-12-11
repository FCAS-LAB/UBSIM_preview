#include <stdint.h>
#define FLAG_EMPTY 0ULL
#define FLAG_GEMM_PART 0x47454D4D5F504152ULL
#define FLAG_GEMM_DONE 0x47454D4D5F444F4EULL
#define DEFAULT_MAX_POLLS 200000UL

struct gemm_result { uint64_t flag; uint64_t seq; float checksum; };
static volatile struct gemm_result mailbox __attribute__((aligned(4096)));

static long syscall3(long n, long a0, long a1, long a2) { long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n),"D"(a0),"S"(a1),"d"(a2) : "rcx","r11","memory"); return r; }
static void syscall1(long n, long a0) { syscall3(n,a0,0,0); }
static void write_str(const char *s) { long n=0; while(s[n])n++; syscall3(1,1,(long)s,n); }
static void write_float(float f) { int ip=(int)f; int fp=(int)((f-(float)ip)*1000000.0f); if(fp<0){ip=-ip;fp=-fp;} char b[32]; int p=0; if(ip==0)b[p++]='0'; else{char t[16];int tp=0; while(ip){t[tp++]='0'+(ip%10);ip/=10;} while(tp)b[p++]=t[--tp];} b[p++]='.'; for(int i=0;i<6;i++){b[p++]='0'+(fp%10);fp/=10;} b[p]=0; write_str(b); }
static void mfence_all(void) { __asm__ volatile("mfence" ::: "memory"); }
static void clflush_one(volatile void *p) { __asm__ volatile("clflush (%0)" :: "r"(p) : "memory"); }
static void flush_range(volatile void *a, uint64_t l) { uintptr_t s=(uintptr_t)a&~(uintptr_t)63, e=((uintptr_t)a+l+63U)&~(uintptr_t)63; for(uintptr_t p=s;p<e;p+=64U)clflush_one((volatile void*)p); mfence_all(); }

#define M 4
#define N 4
#define K 4
static float A[M*K], B[K*N], C[(M - M/2)*N];
static void gemm_partial(int sr, int er, float *C) { int rows=er-sr; for(int i=0;i<rows;i++){ int gi=sr+i; for(int j=0;j<N;j++){ float s=0; for(int k=0;k<K;k++) s+=A[gi*K+k]*B[k*N+j]; C[i*N+j]=s; } } }
static float checksum(float *d, int n) { float s=0; for(int i=0;i<n;i++) s+=d[i]; return s; }

void _start() {
    write_str("consumer: start\n");
    for(uint64_t i=0; i<DEFAULT_MAX_POLLS; i++) {
        flush_range(&mailbox, sizeof(mailbox));
        if(mailbox.flag == FLAG_GEMM_PART && mailbox.seq == 1) {
            float remote = mailbox.checksum;
            write_str("consumer: received partial checksum = "); write_float(remote); write_str("\n");
            for(int j=0;j<M*K;j++) A[j]=0.01f;
            for(int j=0;j<K*N;j++) B[j]=0.02f;
            gemm_partial(M/2, M, C);
            float local_cs = checksum(C, (M - M/2)*N);
            float total = remote + local_cs;
            write_str("consumer: total checksum = "); write_float(total); write_str("\n");

            mailbox.flag = FLAG_EMPTY; mailbox.seq = 2; mailbox.checksum = total;
            flush_range(&mailbox, sizeof(mailbox));
            mailbox.flag = FLAG_GEMM_DONE; flush_range(&mailbox, sizeof(mailbox));
            write_str("consumer: published total checksum\n");
            syscall1(60, 0);
        }
    }
    write_str("consumer: timeout\n");
    syscall1(60, 1);
}
