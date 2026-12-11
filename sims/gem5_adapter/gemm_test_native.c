#include <stdio.h>

#define M 4
#define N 4
#define K 4

float A[M*K] = {0.01,0.01,0.01,0.01, 0.01,0.01,0.01,0.01, 0.01,0.01,0.01,0.01, 0.01,0.01,0.01,0.01};
float B[K*N] = {0.02,0.02,0.02,0.02, 0.02,0.02,0.02,0.02, 0.02,0.02,0.02,0.02, 0.02,0.02,0.02,0.02};
float C[M*N];

void gemm() {
    for (int i=0;i<M;i++) for(int j=0;j<N;j++) {
        float s=0;
        for(int k=0;k<K;k++) s += A[i*K+k] * B[k*N+j];
        C[i*N+j] = s;
    }
}
float checksum() { float s=0; for(int i=0;i<M*N;i++) s+=C[i]; return s; }
int main() {
    gemm();
    printf("native GEMM checksum: %f\n", checksum());
    return 0;
}
