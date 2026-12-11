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

// 简洁版 write 系列（与 pingpong 相同风格）
static long syscall3(long n, long a0, long a1, long a2) {
    long ret;
    __asm__ volatile("syscall" : "=a"(ret) : "a"(n), "D"(a0), "S"(a1), "d"(a2) : "rcx", "r11", "memory");
    return ret;
}
static void syscall1(long n, long a0) { syscall3(n, a0, 0, 0); }
static void write_str(const char *s) {
    long len = 0;
    while (s[len]) len++;
    syscall3(1, 1, (long)s, len);
}
static void write_float(float f) {
    // 简易输出，仅用于调试
    int int_part = (int)f;
    int frac_part = (int)((f - (float)int_part) * 1000000.0f);
    if (frac_part < 0) { int_part = -int_part; frac_part = -frac_part; }
    char buf[32]; int pos = 0;
    if (int_part == 0) buf[pos++] = '0';
    else {
        char tmp[16]; int tpos = 0;
        while (int_part) { tmp[tpos++] = '0' + (int_part % 10); int_part /= 10; }
        while (tpos) buf[pos++] = tmp[--tpos];
    }
    buf[pos++] = '.';
    for (int i = 0; i < 6; i++) { buf[pos++] = '0' + (frac_part % 10); frac_part /= 10; }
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

// GEMM 参数
#define M 256
#define N 128
#define K 256
#define ALPHA 1.0f

static float gemm_A[M * K];
static float gemm_B[K * N];
static float gemm_C[(M/2) * N];   // producer 负责 0..M/2 行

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
static float checksum(float *data, int n) {
    float s = 0.0f;
    for (int i = 0; i < n; i++) s += data[i];
    return s;
}

void run_producer() {
    for (int i = 0; i < M * K; i++) gemm_A[i] = 0.01f;
    for (int i = 0; i < K * N; i++) gemm_B[i] = 0.02f;

    gemm_partial(0, M/2, gemm_A, gemm_B, gemm_C);
    float local_cs = checksum(gemm_C, (M/2) * N);
    write_str("gemm_producer: partial checksum = ");
    write_float(local_cs);
    write_str("\n");

    // 写入 mailbox
    mailbox.flag = FLAG_EMPTY;
    mailbox.seq = 1;
    mailbox.checksum = local_cs;
    flush_range(&mailbox, sizeof(mailbox));
    mailbox.flag = FLAG_GEMM_PART;
    flush_range(&mailbox, sizeof(mailbox));
    write_str("gemm_producer: published partial checksum\n");

    // 等待 consumer 写回总 checksum
    for (volatile uint64_t i = 0; i < 200000UL; i++) {
        flush_range(&mailbox, sizeof(mailbox));
        if (mailbox.flag == FLAG_GEMM_DONE) {
            write_str("gemm_producer: received total checksum = ");
            write_float(mailbox.checksum);
            write_str("\n");
            return;
        }
    }
    write_str("gemm_producer: timeout waiting for consumer\n");
}

int run_app(int argc, char **argv) { (void)argc; (void)argv; run_producer(); return 0; }
void c_start(long *stack) {
    int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    int rc = run_app(argc, argv);
    syscall1(60, rc);
    __builtin_unreachable();
}
__asm__(".global _start\n_start:\n    mov %rsp, %rdi\n    call c_start\n");
