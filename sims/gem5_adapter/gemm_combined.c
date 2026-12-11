#include <stdint.h>

#define FLAG_EMPTY 0ULL
#define FLAG_GEMM_PART 0x47454D4D5F504152ULL
#define FLAG_GEMM_DONE 0x47454D4D5F444F4EULL
#define DEFAULT_MAX_POLLS 200000UL

struct gemm_result {
    uint64_t flag;
    uint64_t seq;
    float checksum;
};

static volatile struct gemm_result mailbox __attribute__((aligned(4096)));

// 完全复用 MLP 的 syscall 和输出函数
static long syscall3(long number, long arg0, long arg1, long arg2) {
    long result;
    __asm__ volatile("syscall" : "=a"(result) : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2) : "rcx", "r11", "memory");
    return result;
}
static void syscall1(long number, long arg0) {
    __asm__ volatile("syscall" :: "a"(number), "D"(arg0) : "rcx", "r11", "memory");
}
static void write_str(const char *s) {
    long n = 0; while (s[n]) n++;
    syscall3(1, 1, (long)s, n);
}
static void write_float(float f) {
    int ip = (int)f;
    int fp = (int)((f - (float)ip) * 1000000.0f);
    if (fp < 0) { ip = -ip; fp = -fp; }
    char buf[32]; int pos = 0;
    if (ip == 0) buf[pos++] = '0';
    else { char tmp[16]; int tp=0; while(ip){tmp[tp++]='0'+(ip%10);ip/=10;} while(tp)buf[pos++]=tmp[--tp]; }
    buf[pos++] = '.';
    for (int i=0; i<6; i++) { buf[pos++]='0'+(fp%10); fp/=10; }
    buf[pos] = 0;
    write_str(buf);
}
static void mfence_all(void) { __asm__ volatile("mfence" ::: "memory"); }
static void clflush_one(volatile void *p) { __asm__ volatile("clflush (%0)" :: "r"(p) : "memory"); }
static void flush_range(volatile void *addr, uint64_t len) {
    uintptr_t start = (uintptr_t)addr & ~(uintptr_t)63;
    uintptr_t end = ((uintptr_t)addr + len + 63U) & ~(uintptr_t)63;
    for (uintptr_t p=start; p<end; p+=64U) clflush_one((volatile void*)p);
    mfence_all();
}

// GEMM 参数（4x4x4）
#define M 4
#define N 4
#define K 4
static float gemm_A[M*K], gemm_B[K*N], gemm_C[(M/2)*N];

static void gemm_partial(int start_row, int end_row, float *C) {
    int rows = end_row - start_row;
    for (int i=0; i<rows; i++) {
        int gi = start_row + i;
        for (int j=0; j<N; j++) {
            float s = 0.0f;
            for (int k=0; k<K; k++) s += gemm_A[gi*K+k] * gemm_B[k*N+j];
            C[i*N+j] = s;
        }
    }
}
static float checksum(float *data, int n) { float s=0; for(int i=0;i<n;i++) s+=data[i]; return s; }

static void publish_gemm_partial() {
    float cs = checksum(gemm_C, (M/2)*N);
    mailbox.flag = FLAG_EMPTY;
    mailbox.seq = 1;
    mailbox.checksum = cs;
    flush_range(&mailbox, sizeof(mailbox));
    mailbox.flag = FLAG_GEMM_PART;
    flush_range(&mailbox, sizeof(mailbox));
    write_str("producer: partial checksum = ");
    write_float(cs);
    write_str("\n");
}

static int run_producer() {
    write_str("producer: start\n");
    for (int i=0; i<M*K; i++) gemm_A[i]=0.01f;
    for (int i=0; i<K*N; i++) gemm_B[i]=0.02f;
    gemm_partial(0, M/2, gemm_C);
    publish_gemm_partial();

    // 等待 consumer 回复 total checksum
    for (uint64_t i=0; i<DEFAULT_MAX_POLLS; i++) {
        flush_range(&mailbox, sizeof(mailbox));
        if (mailbox.flag == FLAG_GEMM_DONE && mailbox.seq == 2) {
            write_str("producer: received total checksum = ");
            write_float(mailbox.checksum);
            write_str("\n");
            return 0;
        }
    }
    write_str("producer: timeout\n");
    return 1;
}

static int run_consumer() {
    write_str("consumer: start\n");
    for (uint64_t i=0; i<DEFAULT_MAX_POLLS; i++) {
        flush_range(&mailbox, sizeof(mailbox));
        if (mailbox.flag == FLAG_GEMM_PART && mailbox.seq == 1) {
            float remote_cs = mailbox.checksum;
            write_str("consumer: received partial checksum = ");
            write_float(remote_cs);
            write_str("\n");

            for (int j=0; j<M*K; j++) gemm_A[j]=0.01f;
            for (int j=0; j<K*N; j++) gemm_B[j]=0.02f;
            float local_C[(M - M/2)*N];
            gemm_partial(M/2, M, local_C);
            float local_cs = checksum(local_C, (M - M/2)*N);
            float total = remote_cs + local_cs;
            write_str("consumer: total checksum = ");
            write_float(total);
            write_str("\n");

            mailbox.flag = FLAG_EMPTY;
            mailbox.seq = 2;
            mailbox.checksum = total;
            flush_range(&mailbox, sizeof(mailbox));
            mailbox.flag = FLAG_GEMM_DONE;
            flush_range(&mailbox, sizeof(mailbox));
            write_str("consumer: published total checksum\n");
            return 0;
        }
    }
    write_str("consumer: timeout\n");
    return 1;
}

static int str_eq(const char *a, const char *b) {
    while (*a && *b && *a == *b) { ++a; ++b; }
    return *a == '\0' && *b == '\0';
}

int run_app(int argc, char **argv) {
    const char *role = "producer";
    for (int i=1; i<argc; i++) {
        if (str_eq(argv[i], "--role") && i+1 < argc) role = argv[++i];
        else if (str_eq(argv[i], "producer")) role = "producer";
        else if (str_eq(argv[i], "consumer")) role = "consumer";
    }
    if (str_eq(role, "producer")) return run_producer();
    else if (str_eq(role, "consumer")) return run_consumer();
    return 1;
}

void _start(void) {
    long *sp;
    __asm__ volatile("mov %%rsp, %0" : "=r"(sp));
    int argc = (int)sp[0];
    char **argv = (char **)&sp[1];
    int rc = run_app(argc, argv);
    syscall1(60, rc);
    for (;;) {}
}
