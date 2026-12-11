#include <stdint.h>
#include <stddef.h>

#define BUFFER_SIZE (8UL * 1024UL * 1024UL)
#define DEFAULT_PHASES 4UL
#define DEFAULT_COMPUTE_ITERS 300000UL
#define DEFAULT_COMM_OPS 64UL
#define DEFAULT_STRIDE 131072UL

static unsigned char comm_buffer[BUFFER_SIZE] __attribute__((aligned(4096)));
static volatile uint64_t global_sink;

static long syscall3(long number, long arg0, long arg1, long arg2)
{
    long result;
    __asm__ volatile(
        "syscall"
        : "=a"(result)
        : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2)
        : "rcx", "r11", "memory");
    return result;
}

static void syscall1(long number, long arg0)
{
    __asm__ volatile(
        "syscall"
        :
        : "a"(number), "D"(arg0)
        : "rcx", "r11", "memory");
}

static void write_str(const char *s)
{
    long n = 0;
    while (s[n] != '\0') {
        ++n;
    }
    syscall3(1, 1, (long)s, n);
}

static void write_u64(uint64_t value)
{
    char buf[32];
    int pos = 0;
    if (value == 0) {
        syscall3(1, 1, (long)"0", 1);
        return;
    }
    while (value > 0 && pos < (int)sizeof(buf)) {
        buf[pos++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (pos > 0) {
        --pos;
        syscall3(1, 1, (long)&buf[pos], 1);
    }
}

static int str_eq(const char *a, const char *b)
{
    while (*a && *b && *a == *b) {
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static uint64_t parse_u64(const char *s, uint64_t fallback)
{
    uint64_t v = 0;
    int seen = 0;
    while (*s >= '0' && *s <= '9') {
        seen = 1;
        v = v * 10 + (uint64_t)(*s - '0');
        ++s;
    }
    return seen ? v : fallback;
}

static void parse_args(int argc, char **argv, uint64_t *phases, uint64_t *compute_iters,
                       uint64_t *comm_ops, uint64_t *stride)
{
    for (int i = 1; i < argc; ++i) {
        if (str_eq(argv[i], "--phases") && i + 1 < argc) {
            *phases = parse_u64(argv[++i], *phases);
        } else if (str_eq(argv[i], "--compute-iters") && i + 1 < argc) {
            *compute_iters = parse_u64(argv[++i], *compute_iters);
        } else if (str_eq(argv[i], "--comm-ops") && i + 1 < argc) {
            *comm_ops = parse_u64(argv[++i], *comm_ops);
        } else if (str_eq(argv[i], "--stride") && i + 1 < argc) {
            *stride = parse_u64(argv[++i], *stride);
        }
    }
}

static uint64_t compute_phase(uint64_t iters, uint64_t seed)
{
    uint64_t x = seed ^ 0x9e3779b97f4a7c15ULL;
    for (uint64_t i = 0; i < iters; ++i) {
        x ^= x << 7;
        x ^= x >> 9;
        x += 0xD1B54A32D192ED03ULL + i;
        x = (x << 13) | (x >> 51);
    }
    global_sink ^= x;
    return x;
}

static void communication_phase(uint64_t phase, uint64_t comm_ops, uint64_t stride)
{
    volatile uint64_t *words = (volatile uint64_t *)comm_buffer;
    uint64_t word_count = BUFFER_SIZE / sizeof(uint64_t);
    uint64_t stride_words = stride / sizeof(uint64_t);
    if (stride_words == 0) {
        stride_words = 1;
    }

    for (uint64_t i = 0; i < comm_ops; ++i) {
        uint64_t idx = (phase * 4099UL + i * stride_words) % word_count;
        uint64_t v = words[idx];
        v ^= (phase << 32) ^ i ^ global_sink;
        words[idx] = v;
        global_sink += v + idx;
    }
}

static void run_workload(uint64_t phases, uint64_t compute_iters, uint64_t comm_ops, uint64_t stride)
{
    write_str("ubsim compute+comm demo start phases=");
    write_u64(phases);
    write_str(" compute_iters=");
    write_u64(compute_iters);
    write_str(" comm_ops=");
    write_u64(comm_ops);
    write_str("\n");

    for (uint64_t p = 0; p < phases; ++p) {
        write_str("phase ");
        write_u64(p);
        write_str(" compute\n");
        uint64_t c = compute_phase(compute_iters, p + 1);
        global_sink ^= c;

        write_str("phase ");
        write_u64(p);
        write_str(" communicate\n");
        communication_phase(p, comm_ops, stride);
    }

    write_str("ubsim compute+comm demo done sink=");
    write_u64(global_sink);
    write_str("\n");
}

void c_start(long *stack)
{
    int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    uint64_t phases = DEFAULT_PHASES;
    uint64_t compute_iters = DEFAULT_COMPUTE_ITERS;
    uint64_t comm_ops = DEFAULT_COMM_OPS;
    uint64_t stride = DEFAULT_STRIDE;

    parse_args(argc, argv, &phases, &compute_iters, &comm_ops, &stride);
    run_workload(phases, compute_iters, comm_ops, stride);
    syscall1(60, 0);
    __builtin_unreachable();
}

__asm__(
    ".global _start\n"
    "_start:\n"
    "    mov %rsp, %rdi\n"
    "    call c_start\n");
