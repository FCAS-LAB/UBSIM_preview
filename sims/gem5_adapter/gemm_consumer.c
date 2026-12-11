#include <stdint.h>

#define FLAG_EMPTY 0ULL
#define FLAG_GEMM_PART 0x47454D4D5F504152ULL
#define FLAG_GEMM_DONE 0x47454D4D5F444F4EULL

struct mailbox_msg {
    uint64_t flag;
    uint64_t seq;
    float checksum;
    uint8_t _padding[64 - 12];
};

static volatile struct mailbox_msg mailbox __attribute__((aligned(4096)));

static long syscall3(long n, long a0, long a1, long a2) {
    long ret;
    __asm__ volatile("syscall" : "=a"(ret) : "a"(n), "D"(a0), "S"(a1), "d"(a2) : "rcx", "r11", "memory");
    return ret;
}
static void syscall1(long n, long a0) { syscall3(n, a0, 0, 0); }
static void write_str(const char *s) {
    long len = 0; while (s[len]) len++;
    syscall3(1, 1, (long)s, len);
}
static void write_float(float f) {
    int ip = (int)f;
    int fp = (int)((f - (float)ip) * 1000000.0f);
    if (fp < 0) { ip = -ip; fp = -fp; }
    char buf[32]; int pos = 0;
    if (ip == 0) buf[pos++] = '0';
    else {
        char tmp[16]; int tp = 0;
        while (ip) { tmp[tp++] = '0' + (ip % 10); ip /= 10; }
        while (tp) buf[pos++] = tmp[--tp];
    }
    buf[pos++] = '.';
    for (int i = 0; i < 6; i++) { buf[pos++] = '0' + (fp % 10); fp /= 10; }
    buf[pos] = '\0';
    write_str(buf);
}

static void mfence_all(void) { __asm__ volatile("mfence" ::: "memory"); }
static void clflush_one(volatile void *p) { __asm__ volatile("clflush (%0)" :: "r"(p) : "memory"); }
static void flush_range(volatile void *addr, uint64_t len) {
    uintptr_t start = (uintptr_t)addr & ~(uintptr_t)63;
    uintptr_t end = ((uintptr_t)addr + len + 63U) & ~(uintptr_t)63;
    for (uintptr_t p = start; p < end; p += 64U) clflush_one((volatile void *)p);
    mfence_all();
}

#define M 256
#define N 128
#define K 256
#define ALPHA 1.0f

static float gemm_A[M * K];
static float gemm_B[K * N];
static float gemm_C[(M - M/2) * N];   // consumer 负责 M/2 .. M-1

static void gemm_partial(int sr, int er, float *A, float *B, float *C) {
    int rows = er - sr;
    for (int i = 0; i < rows; i++) {
        int gi = sr + i;
        for (int j = 0; j < N; j++) {
            float sum = 0.0f;
            for (int k = 0; k < K; k++) sum += A[gi * K + k] * B[k * N + j];
            C[i * N + j] = ALPHA * sum;
        }
    }
}
static float checksum(float *data, int n) { float s=0.0f; for(int i=0;i<n;i++) s+=data[i]; return s; }

void run_consumer() {
    // 等待 producer 的部分 checksum
    for (volatile uint64_t i = 0; i < 200000UL; i++) {
        flush_range(&mailbox, sizeof(mailbox));
        if (mailbox.flag == FLAG_GEMM_PART) {
            float remote_cs = mailbox.checksum;
            write_str("gemm_consumer: received partial checksum = ");
            write_float(remote_cs);
            write_str("\n");

            for (int i = 0; i < M * K; i++) gemm_A[i] = 0.01f;
            for (int i = 0; i < K * N; i++) gemm_B[i] = 0.02f;
            gemm_partial(M/2, M, gemm_A, gemm_B, gemm_C);
            float local_cs = checksum(gemm_C, (M - M/2) * N);
            float total = remote_cs + local_cs;
            write_str("gemm_consumer: total checksum = ");
            write_float(total);
            write_str("\n");

            // 写回总 checksum
            mailbox.flag = FLAG_EMPTY;
            mailbox.seq = 2;
            mailbox.checksum = total;
            flush_range(&mailbox, sizeof(mailbox));
            mailbox.flag = FLAG_GEMM_DONE;
            flush_range(&mailbox, sizeof(mailbox));
            write_str("gemm_consumer: published total checksum\n");
            return;
        }
    }
    write_str("gemm_consumer: timeout waiting for producer\n");
}

int run_app(int argc, char **argv) { (void)argc; (void)argv; run_consumer(); return 0; }
void c_start(long *stack) {
    int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    int rc = run_app(argc, argv);
    syscall1(60, rc);
    __builtin_unreachable();
}
__asm__(".global _start\n_start:\n    mov %rsp, %rdi\n    call c_start\n");
