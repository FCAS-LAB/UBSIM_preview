#include <stdint.h>
#include <stddef.h>

#define FLAG_EMPTY 0ULL
#define FLAG_PING 0x50494E475F474D35ULL
#define FLAG_PONG 0x504F4E475F474D35ULL
#define DEFAULT_MAX_POLLS 200000UL

struct mailbox_msg {
    uint64_t flag;
    uint64_t seq;
    uint64_t checksum;
    char payload[64];
};

static volatile struct mailbox_msg mailbox __attribute__((aligned(4096)));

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

static void copy_str(volatile char *dst, const char *src)
{
    uint64_t i = 0;
    for (; i + 1 < sizeof(mailbox.payload) && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
    for (++i; i < sizeof(mailbox.payload); ++i) {
        dst[i] = '\0';
    }
}

static uint64_t checksum_payload(volatile const char *payload)
{
    uint64_t sum = 1469598103934665603ULL;
    for (uint64_t i = 0; i < sizeof(mailbox.payload); ++i) {
        sum ^= (uint64_t)(unsigned char)payload[i];
        sum *= 1099511628211ULL;
    }
    return sum;
}

static int payload_eq(volatile const char *payload, const char *expected)
{
    uint64_t i = 0;
    while (i < sizeof(mailbox.payload) && expected[i] != '\0') {
        if (payload[i] != expected[i]) {
            return 0;
        }
        ++i;
    }
    return i < sizeof(mailbox.payload) && payload[i] == '\0' && expected[i] == '\0';
}

static void print_payload(volatile const char *payload)
{
    char buf[65];
    uint64_t i = 0;
    for (; i < sizeof(mailbox.payload) && payload[i] != '\0'; ++i) {
        buf[i] = payload[i];
    }
    buf[i] = '\0';
    write_str(buf);
}

static void publish_message(uint64_t flag, uint64_t seq, const char *payload)
{
    mailbox.flag = FLAG_EMPTY;
    mailbox.seq = seq;
    copy_str(mailbox.payload, payload);
    mailbox.checksum = checksum_payload(mailbox.payload);
    flush_range(&mailbox, sizeof(mailbox));
    mailbox.flag = flag;
    flush_range(&mailbox, sizeof(mailbox));
}

static uint64_t load_flag(void)
{
    flush_range(&mailbox, sizeof(mailbox));
    return mailbox.flag;
}

    write_str("gemm_producer test: hello from gemm!\n");
    return 0;
{
    write_str("pingpong sender: start\n");
    publish_message(FLAG_EMPTY, 0, "");
    publish_message(FLAG_PING, 1, "hello-from-gem5-0");
    write_str("pingpong sender: sent PING seq=1 payload=hello-from-gem5-0\n");

    for (uint64_t i = 0; i < max_polls; ++i) {
        if (load_flag() == FLAG_PONG && mailbox.seq == 1) {
            const uint64_t checksum = checksum_payload(mailbox.payload);
            write_str("pingpong sender: received PONG seq=");
            write_u64(mailbox.seq);
            write_str(" payload=");
            print_payload(mailbox.payload);
            write_str(" checksum_ok=");
            write_str(checksum == mailbox.checksum ? "yes" : "no");
            write_str("\n");
            return payload_eq(mailbox.payload, "pong-from-gem5-1") && checksum == mailbox.checksum ? 0 : 2;
        }
    }

    write_str("pingpong sender: timeout waiting for PONG\n");
    return 3;

static int run_receiver(uint64_t max_polls)
{
    write_str("pingpong receiver: start\n");
    for (uint64_t i = 0; i < max_polls; ++i) {
        if (load_flag() == FLAG_PING && mailbox.seq == 1) {
            const uint64_t checksum = checksum_payload(mailbox.payload);
            write_str("pingpong receiver: received PING seq=");
            write_u64(mailbox.seq);
            write_str(" payload=");
            print_payload(mailbox.payload);
            write_str(" checksum_ok=");
            write_str(checksum == mailbox.checksum ? "yes" : "no");
            write_str("\n");
            if (!payload_eq(mailbox.payload, "hello-from-gem5-0") || checksum != mailbox.checksum) {
                return 2;
            }
            publish_message(FLAG_PONG, 1, "pong-from-gem5-1");
            write_str("pingpong receiver: sent PONG seq=1 payload=pong-from-gem5-1\n");
            return 0;
        }
    }

    write_str("pingpong receiver: timeout waiting for PING\n");
    return 3;
}

static int run_app(int argc, char **argv)
{
    const char *role = "sender";
    uint64_t max_polls = DEFAULT_MAX_POLLS;
    for (int i = 1; i < argc; ++i) {
        if (str_eq(argv[i], "--role") && i + 1 < argc) {
            role = argv[++i];
        } else if (str_eq(argv[i], "--max-polls") && i + 1 < argc) {
            max_polls = parse_u64(argv[++i], max_polls);
        }
    }

    if (str_eq(role, "sender")) {
        return run_sender(max_polls);
    }
    if (str_eq(role, "receiver")) {
        return run_receiver(max_polls);
    }

    write_str("pingpong: unknown role\n");
    return 1;
}

void c_start(long *stack)
{
    int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    int rc = run_app(argc, argv);
    syscall1(60, rc);
    __builtin_unreachable();
}

__asm__(
    ".global _start\n"
    "_start:\n"
    "    mov %rsp, %rdi\n"
    "    call c_start\n");
