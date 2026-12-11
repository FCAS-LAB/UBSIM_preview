#include <stdint.h>

#define FLAG_EMPTY 0ULL
#define FLAG_MLP_RESULT 0x4D4C505F52455355ULL
#define DEFAULT_MAX_POLLS 200000UL
#define DEFAULT_ITERS 64UL
#define INPUT_DIM 16
#define HIDDEN_DIM 16
#define OUTPUT_DIM 4

struct mlp_result {
    uint64_t flag;
    uint64_t seq;
    uint64_t checksum;
    uint64_t iterations;
    int64_t logits[OUTPUT_DIM];
};

static volatile struct mlp_result mailbox __attribute__((aligned(4096)));

static const int64_t input[INPUT_DIM] = {
    3, -1, 5, 7, -2, 4, 1, -6, 8, 2, -3, 6, 9, -4, 0, 5
};

static const int64_t w1[HIDDEN_DIM][INPUT_DIM] = {
    {1, -2, 3, 1, -1, 2, 0, 1, -3, 2, 1, -1, 2, 0, 1, -2},
    {2, 1, -1, 3, 0, -2, 1, 2, 1, -3, 2, 1, -1, 2, 0, 1},
    {-1, 2, 1, -2, 3, 1, 2, 0, 1, -1, 2, -3, 1, 0, 2, 1},
    {3, 0, 2, 1, -2, 1, -1, 2, 0, 3, -1, 2, 1, -2, 1, 0},
    {0, 1, -3, 2, 1, 0, 2, -1, 3, 1, -2, 1, 0, 2, -1, 3},
    {1, 3, 0, -1, 2, 1, -2, 3, 0, 1, 2, -1, 3, 0, -2, 1},
    {-2, 1, 2, 0, 1, -3, 2, 1, 0, -1, 3, 2, 1, 0, -2, 1},
    {2, -1, 0, 3, 1, 2, -1, 0, 3, 1, -2, 0, 1, 3, -1, 2},
    {1, 0, 3, -2, 1, 0, 2, 1, -1, 3, 0, 2, -2, 1, 0, 3},
    {0, 2, 1, 0, -3, 2, 1, -1, 0, 3, 2, 1, 0, -2, 3, 1},
    {3, 1, -2, 0, 2, 1, 0, -1, 3, 2, 1, -2, 0, 2, 1, 0},
    {1, -1, 2, 3, 0, 1, -2, 2, 3, 0, 1, -1, 2, 0, 3, -2},
    {-1, 3, 1, 0, 2, -2, 1, 3, 0, 2, -1, 1, 3, 0, 2, -2},
    {2, 0, 1, -1, 3, 2, 0, 1, -2, 3, 1, 0, 2, -1, 3, 1},
    {0, -2, 3, 1, 0, 2, 1, -1, 3, 0, 2, 1, -2, 3, 0, 1},
    {1, 2, 0, 3, -1, 1, 2, 0, -3, 1, 2, 0, 3, -1, 1, 2}
};

static const int64_t b1[HIDDEN_DIM] = {1, -2, 3, 0, 2, -1, 1, 3, -2, 0, 1, -3, 2, 0, -1, 2};

static const int64_t w2[OUTPUT_DIM][HIDDEN_DIM] = {
    {1, 0, -2, 3, 1, -1, 2, 0, 3, -2, 1, 0, 2, -1, 3, 1},
    {-1, 2, 0, 1, 3, 0, -2, 1, 0, 2, -1, 3, 1, 0, 2, -2},
    {2, -1, 3, 0, 1, 2, 0, -3, 1, 0, 2, -1, 3, 1, 0, 2},
    {0, 3, 1, -2, 0, 1, 3, 2, -1, 0, 1, 2, -3, 0, 1, 3}
};

static const int64_t b2[OUTPUT_DIM] = {2, -1, 3, 0};

static long syscall3(long number, long arg0, long arg1, long arg2)
{
    long result;
    __asm__ volatile("syscall" : "=a"(result) : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2) : "rcx", "r11", "memory");
    return result;
}

static void syscall1(long number, long arg0)
{
    __asm__ volatile("syscall" : : "a"(number), "D"(arg0) : "rcx", "r11", "memory");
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

static void write_i64(int64_t value)
{
    if (value < 0) {
        syscall3(1, 1, (long)"-", 1);
        write_u64((uint64_t)(-value));
    } else {
        write_u64((uint64_t)value);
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

static void mfence_all(void)
{
    __asm__ volatile("mfence" ::: "memory");
}

static void clflush_one(volatile void *p)
{
    __asm__ volatile("clflush (%0)" :: "r"(p) : "memory");
}

static void flush_range(volatile void *addr, uint64_t len)
{
    uintptr_t start = (uintptr_t)addr & ~(uintptr_t)63;
    uintptr_t end = ((uintptr_t)addr + len + 63U) & ~(uintptr_t)63;
    for (uintptr_t p = start; p < end; p += 64U) {
        clflush_one((volatile void *)p);
    }
    mfence_all();
}

static uint64_t checksum_result(volatile const struct mlp_result *r)
{
    uint64_t sum = 1469598103934665603ULL;
    sum ^= r->seq; sum *= 1099511628211ULL;
    sum ^= r->iterations; sum *= 1099511628211ULL;
    for (int i = 0; i < OUTPUT_DIM; ++i) {
        sum ^= (uint64_t)r->logits[i];
        sum *= 1099511628211ULL;
    }
    return sum;
}

static int argmax(const int64_t *values)
{
    int best = 0;
    for (int i = 1; i < OUTPUT_DIM; ++i) {
        if (values[i] > values[best]) {
            best = i;
        }
    }
    return best;
}

static void run_mlp(uint64_t iterations, int64_t logits[OUTPUT_DIM])
{
    int64_t hidden[HIDDEN_DIM];
    for (int o = 0; o < OUTPUT_DIM; ++o) {
        logits[o] = 0;
    }

    for (uint64_t iter = 0; iter < iterations; ++iter) {
        for (int h = 0; h < HIDDEN_DIM; ++h) {
            int64_t acc = b1[h] + (int64_t)(iter & 7U) - 3;
            for (int i = 0; i < INPUT_DIM; ++i) {
                acc += input[i] * w1[h][i];
            }
            hidden[h] = acc > 0 ? acc : 0;
        }

        int64_t local[OUTPUT_DIM];
        for (int o = 0; o < OUTPUT_DIM; ++o) {
            int64_t acc = b2[o];
            for (int h = 0; h < HIDDEN_DIM; ++h) {
                acc += hidden[h] * w2[o][h];
            }
            local[o] = acc;
            logits[o] += acc;
        }
    }
}

static void publish_result(uint64_t iterations)
{
    int64_t logits[OUTPUT_DIM];
    run_mlp(iterations, logits);

    mailbox.flag = FLAG_EMPTY;
    mailbox.seq = 1;
    mailbox.iterations = iterations;
    for (int i = 0; i < OUTPUT_DIM; ++i) {
        mailbox.logits[i] = logits[i];
    }
    mailbox.checksum = checksum_result(&mailbox);
    flush_range(&mailbox, sizeof(mailbox));
    mailbox.flag = FLAG_MLP_RESULT;
    flush_range(&mailbox, sizeof(mailbox));

    write_str("mlp producer: result ready seq=1 class=");
    write_u64((uint64_t)argmax(logits));
    write_str(" logits=");
    for (int i = 0; i < OUTPUT_DIM; ++i) {
        if (i != 0) write_str(",");
        write_i64(logits[i]);
    }
    write_str("\n");
}

static uint64_t load_flag(void)
{
    flush_range(&mailbox, sizeof(mailbox));
    return mailbox.flag;
}

static int run_producer(uint64_t iterations)
{
    write_str("mlp producer: start\n");
    publish_result(iterations);
    return 0;
}

static int run_consumer(uint64_t max_polls)
{
    write_str("mlp consumer: start\n");
    for (uint64_t i = 0; i < max_polls; ++i) {
        if (load_flag() == FLAG_MLP_RESULT && mailbox.seq == 1) {
            int64_t logits[OUTPUT_DIM];
            for (int j = 0; j < OUTPUT_DIM; ++j) {
                logits[j] = mailbox.logits[j];
            }
            uint64_t checksum = checksum_result(&mailbox);
            write_str("mlp consumer: received result seq=1 class=");
            write_u64((uint64_t)argmax(logits));
            write_str(" logits=");
            for (int j = 0; j < OUTPUT_DIM; ++j) {
                if (j != 0) write_str(",");
                write_i64(logits[j]);
            }
            write_str(" checksum_ok=");
            write_str(checksum == mailbox.checksum ? "yes" : "no");
            write_str("\n");
            return checksum == mailbox.checksum ? 0 : 2;
        }
    }
    write_str("mlp consumer: timeout waiting for result\n");
    return 3;
}

static int run_app(int argc, char **argv)
{
#ifdef DEFAULT_ROLE_CONSUMER
    const char *role = "consumer";
#else
    const char *role = "producer";
#endif
    uint64_t iterations = DEFAULT_ITERS;
    uint64_t max_polls = DEFAULT_MAX_POLLS;
    for (int i = 1; i < argc; ++i) {
        if (str_eq(argv[i], "--role") && i + 1 < argc) {
            role = argv[++i];
        } else if (str_eq(argv[i], "producer") || str_eq(argv[i], "consumer")) {
            role = argv[i];
        } else if (str_eq(argv[i], "--iters") && i + 1 < argc) {
            iterations = parse_u64(argv[++i], iterations);
        } else if (str_eq(argv[i], "--max-polls") && i + 1 < argc) {
            max_polls = parse_u64(argv[++i], max_polls);
        }
    }

    if (str_eq(role, "producer")) {
        return run_producer(iterations);
    }
    if (str_eq(role, "consumer")) {
        return run_consumer(max_polls);
    }
    write_str("mlp mailbox: unknown role\n");
    return 1;
}

void _start(void)
{
    long *sp;
    __asm__ volatile("mov %%rsp, %0" : "=r"(sp));
    int argc = (int)sp[0];
    char **argv = (char **)&sp[1];
    int rc = run_app(argc, argv);
    syscall1(60, rc);
    for (;;) {}
}
