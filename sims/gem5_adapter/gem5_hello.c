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

void _start(void)
{
    static const char message[] = "ubsim gm/gw hello\n";
    syscall3(1, 1, (long)message, sizeof(message) - 1);
    syscall1(60, 0);
    __builtin_unreachable();
}
