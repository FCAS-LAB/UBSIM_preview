#include <stdint.h>

#define FLAG_EMPTY 0ULL
#define FLAG_GEMM_PART 0x47454D4D5F504152ULL
#define FLAG_GEMM_DONE 0x47454D4D5F444F4EULL
#define DEFAULT_MAX_POLLS 200000UL

struct mailbox_msg {
    uint64_t flag;
    uint64_t seq;
    float checksum;
    uint8_t _padding[64 - 12];
};

static volatile struct mailbox_msg mailbox __attribute__((aligned(4096)));

// syscall 和输出函数（与 producer 相同，省略）
static long syscall3(long n, long a0, long a1, long a2) {
    long r; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a0), "S"(a1), "d"(a2) : "rcx", "r11", "memory"); return r;
}
static void syscall1(long n, long a0) { syscall3(n, a0, 0, 0); }
static void write_str(const char *s) { long n=0; while(s[n])n++; syscall3(1,1,(long)s,n); }
static void write_float(float f) {
    int ip=(int)f; int fp=(int)((f-(float)ip)*1000000.0f); if(fp<0){ip=-ip;fp=-fp;}
    char b[32]; int p=0;
    if(ip==0)b[p++]='0'; else {char t[16];int tp=0; while(ip){t[tp++]='0'+(ip%10);ip/=10;} while(tp)b[p++]=t[--tp];}
    b[p++]='.'; for(int i=0;i<6;i++){b[p++]='0'+(fp%10);fp/=10;} b[p]=0; write_str(b);
}
static void mfence_all(void) { __asm__ volatile("mfence" ::: "memory"); }
static void clflush_one(volatile void *p) { __asm__ volatile("clflush (%0)" :: "r"(p) : "memory"); }
static void flush_range(volatile void *a, uint64_t l) {
    uintptr_t s=(uintptr_t)a&~(uintptr_t)63, e=((uintptr_t)a+l+63U)&~(uintptr_t)63;
    for(uintptr_t p=s;p<e;p+=64U)clflush_one((volatile void*)p); mfence_all();
}

#define M 4
#define N 4
#define K 4
#define ALPHA 1.0f

static float gemm_A[M*K], gemm_B[K*N], gemm_C[(M-M/2)*N];

static void gemm_partial(int sr, int er, float *A, float *B, float *C) {
    int rows=er-sr;
    for(int i=0;i<rows;i++){
        int gi=sr+i;
        for(int j=0;j<N;j++){
            float s=0.0f; for(int k=0;k<K;k++) s+=A[gi*K+k]*B[k*N+j];
            C[i*N+j]=ALPHA*s;
        }
    }
}
static float checksum(const float *d,int n){float s=0.0f; for(int i=0;i<n;i++)s+=d[i]; return s;}

static int run_receiver() {
    write_str("gemm_consumer: start\n");
    for (uint64_t i=0;i<DEFAULT_MAX_POLLS;i++) {
        flush_range(&mailbox, sizeof(mailbox));
        if (mailbox.flag == FLAG_GEMM_PART && mailbox.seq == 1) {
            float remote_cs = mailbox.checksum;
            write_str("gemm_consumer: received partial checksum = ");
            write_float(remote_cs);
            write_str("\n");

            for(int j=0;j<M*K;j++) gemm_A[j]=0.01f;
            for(int j=0;j<K*N;j++) gemm_B[j]=0.02f;
            gemm_partial(M/2,M,gemm_A,gemm_B,gemm_C);
            float local_cs = checksum(gemm_C,(M-M/2)*N);
            float total = remote_cs + local_cs;
            write_str("gemm_consumer: total checksum = ");
            write_float(total);
            write_str("\n");

            mailbox.flag = FLAG_EMPTY;
            mailbox.seq = 2;
            mailbox.checksum = total;
            flush_range(&mailbox,sizeof(mailbox));
            mailbox.flag = FLAG_GEMM_DONE;
            flush_range(&mailbox,sizeof(mailbox));
            write_str("gemm_consumer: published total checksum\n");
            return 0;
        }
    }
    write_str("gemm_consumer: timeout\n");
    return 1;
}

int run_app(int argc, char **argv) { (void)argc;(void)argv; return run_receiver(); }
void c_start(long *stack) {
    int argc=(int)stack[0]; char **argv=(char**)(stack+1);
    int rc=run_app(argc,argv);
    syscall1(60,rc); __builtin_unreachable();
}
__asm__(".global _start\n_start:\n    mov %rsp, %rdi\n    call c_start\n");
