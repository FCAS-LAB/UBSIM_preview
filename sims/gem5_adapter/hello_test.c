#include <stdint.h>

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

static int run_app(int argc, char **argv) {
    write_str("hello from gemm\n");
    return 0;
}

void c_start(long *stack) {
    int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    int rc = run_app(argc, argv);
    syscall1(60, rc);
    __builtin_unreachable();
}
__asm__(".global _start\n_start:\n    mov %rsp, %rdi\n    call c_start\n");
