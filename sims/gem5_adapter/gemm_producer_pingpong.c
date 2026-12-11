// 基于 pingpong sender，计算 GEMM 前半部分，发送 checksum，等待 consumer 回复总 checksum
#include <stdint.h>

#define FLAG_EMPTY 0ULL
#define FLAG_GEMM_PART 0x47454D4D5F504152ULL   // 用自定义 flag 覆盖 PING
#define FLAG_GEMM_DONE 0x47454D4D5F444F4EULL   // 覆盖 PONG
#define DEFAULT_MAX_POLLS 200000UL

struct mailbox_msg {
    uint64_t flag;
    uint64_t seq;
    float checksum;          // 用 float 代替原 payload
    uint8_t _padding[64 - 12];
};

static volatile struct mailbox_msg mailbox __attribute__((aligned(4096)));

// ============= 复用 pingpong 的 syscall 和输出 =============
static long syscall3(long number, long arg0, long arg1, long arg2) {
    long result;
    __asm__ volatile("syscall" : "=a"(result) : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2) : "rcx", "r11", "memory");
    return result;
}
static void syscall1(long number, long arg0) {
    __asm__ volatile("syscall" :: "a"(number), "D"(arg0) : "rcx", "r11", "memory");
}
static void write_str(const char *s) {
    long n = 0; while (s[n]) ++n;
    syscall3(1, 1, (long)s, n);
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
// ======================================================

#define M 4
#define N 4
#define K 4
#define ALPHA 1.0f

static float gemm_A[M * K];
static float gemm_B[K * N];
static float gemm_C[(M/2) * N];

static void gemm_partial(int start_row, int end_row, float *A, float *B, float *C) {
    int rows = end_row - start_row;
    for (int i = 0; i < rows; i++) {
        int gi = start_row + i;
        for (int j = 0; j < N; j++) {
            float sum = 0.0f;
            for (int k = 0; k < K; k++) sum += A[gi * K + k] * B[k * N + j];
            C[i * N + j] = ALPHA * sum;
        }
    }
}
static float checksum(const float *data, int n) { float s=0.0f; for(int i=0;i<n;i++) s+=data[i]; return s; }

static int run_sender() {
    write_str("gemm_producer: start\n");

    for (int i = 0; i < M * K; i++) gemm_A[i] = 0.01f;
    for (int i = 0; i < K * N; i++) gemm_B[i] = 0.02f;
    gemm_partial(0, M/2, gemm_A, gemm_B, gemm_C);
    float local_cs = checksum(gemm_C, (M/2) * N);

    write_str("gemm_producer: partial checksum = ");
    write_float(local_cs);
    write_str("\n");

    mailbox.flag = FLAG_EMPTY;
    mailbox.seq = 1;
    mailbox.checksum = local_cs;
    flush_range(&mailbox, sizeof(mailbox));
    mailbox.flag = FLAG_GEMM_PART;
    flush_range(&mailbox, sizeof(mailbox));
    write_str("gemm_producer: published partial checksum\n");

    for (uint64_t i = 0; i < DEFAULT_MAX_POLLS; i++) {
        flush_range(&mailbox, sizeof(mailbox));
        if (mailbox.flag == FLAG_GEMM_DONE && mailbox.seq == 2) {
            write_str("gemm_producer: received total checksum = ");
            write_float(mailbox.checksum);
            write_str("\n");
            return 0;
        }
    }
    write_str("gemm_producer: timeout waiting for consumer\n");
    return 1;
}

int run_app(int argc, char **argv) { (void)argc; (void)argv; return run_sender(); }
void c_start(long *stack) {
    int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    int rc = run_app(argc, argv);
    syscall1(60, rc);
    __builtin_unreachable();
}
__asm__(".global _start\n_start:\n    mov %rsp, %rdi\n    call c_start\n");
