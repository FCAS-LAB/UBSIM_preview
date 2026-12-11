#include <stdint.h>

static long syscall3(long n, long a0, long a1, long a2) {
    long ret;
    __asm__ volatile("syscall" : "=a"(ret) : "a"(n), "D"(a0), "S"(a1), "d"(a2) : "rcx", "r11", "memory");
    return ret;
}
static void syscall1(long n, long a0) { syscall3(n, a0, 0, 0); }
static void write_str(const char *s) {
    long n=0; while(s[n]) n++;
    syscall3(1,1,(long)s,n);
}
static void write_float(float f) {
    int ip=(int)f;
    int fp=(int)((f-(float)ip)*1000000.0f);
    if(fp<0){ip=-ip;fp=-fp;}
    char buf[32]; int pos=0;
    if(ip==0)buf[pos++]='0'; else{char t[16];int tp=0; while(ip){t[tp++]='0'+(ip%10);ip/=10;} while(tp)buf[pos++]=t[--tp];}
    buf[pos++]='.'; for(int i=0;i<6;i++){buf[pos++]='0'+(fp%10);fp/=10;} buf[pos]=0;
    write_str(buf);
}

#define M 4
#define N 4
#define K 4
static float A[M*K], B[K*N], C[M*N];

void gemm() {
    for(int i=0;i<M;i++) for(int j=0;j<N;j++) {
        float s=0;
        for(int k=0;k<K;k++) s += A[i*K+k] * B[k*N+j];
        C[i*N+j] = s;
    }
}
float checksum() { float s=0; for(int i=0;i<M*N;i++) s+=C[i]; return s; }

void _start() {
    for(int i=0;i<M*K;i++) A[i]=0.01f;
    for(int i=0;i<K*N;i++) B[i]=0.02f;
    gemm();
    float cs = checksum();
    write_str("GEMM standalone checksum: ");
    write_float(cs);
    write_str("\n");
    syscall1(60, 0);
}
