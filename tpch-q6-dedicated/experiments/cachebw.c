#include "lab.h"
#include <omp.h>
#include <sys/mman.h>
int main(){size_t N=(size_t)2<<30;char*b;posix_memalign((void**)&b,2<<20,N);madvise(b,N,MADV_HUGEPAGE);
 #pragma omp parallel for
 for(size_t i=0;i<N;i+=4096)memset(b+i,1,4096);
 for(size_t s=(size_t)1<<20;s<=N;s*=(s<(16u<<20)?4:2)){double best=9;int in=(2ul<<30)/s;if(in>200)in=200;for(int r=0;r<3;r++){double t=omp_get_wtime();
  #pragma omp parallel num_threads(4)
  {int id=omp_get_thread_num();char*p=b+s/4*id;__m512i z=_mm512_setzero_si512();for(int k=0;k<in;k++)for(size_t i=0;i<s/4;i+=256){z=_mm512_xor_si512(z,_mm512_load_si512(p+i));z=_mm512_xor_si512(z,_mm512_load_si512(p+i+64));z=_mm512_xor_si512(z,_mm512_load_si512(p+i+128));z=_mm512_xor_si512(z,_mm512_load_si512(p+i+192));}__asm__ volatile(""::"x"(z));}
  t=(omp_get_wtime()-t)/in;if(t<best)best=t;}
  // 遅延: 1スレッド、乱順のポインタ追跡
  size_t L=s/64;size_t*perm=malloc(L*8);for(size_t i=0;i<L;i++)perm[i]=i;unsigned long x=1;for(size_t i=L-1;i;i--){x=x*6364136223846793005UL+1;size_t j=(x>>33)%i;size_t q=perm[i];perm[i]=perm[j];perm[j]=q;}
  for(size_t i=0;i<L;i++)*(size_t*)(b+i*64)=perm[i]*64;free(perm);size_t c=0;for(size_t i=0;i<(L<3000000?L:3000000);i++)c=*(size_t*)(b+c);double t=omp_get_wtime();for(int i=0;i<1500000;i++)c=*(size_t*)(b+c);t=omp_get_wtime()-t;__asm__ volatile(""::"r"(c));
  printf("%5zu MB: read %6.1f GB/s  latency %5.1f ns\n",s>>20,s/best/1e9,t/1.5e6*1e9);}}
