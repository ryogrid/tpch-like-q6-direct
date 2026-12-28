#define _GNU_SOURCE
#include "lab.h"
#include <omp.h>
#include <unistd.h>
#include <sys/mman.h>
int main(int ac,char**av){size_t N=(size_t)15<<27;char*b;posix_memalign((void**)&b,2<<20,N);madvise(b,N,MADV_HUGEPAGE);
 #pragma omp parallel for
 for(size_t i=0;i<N;i+=4096)memset(b+i,1,4096);
 for(int a=1;a<ac;a++){int us=atoi(av[a])*1000;double T0=omp_get_wtime();printf("gap %3sms:",av[a]);double tl=0;while(omp_get_wtime()-T0<6){double t=omp_get_wtime();
  #pragma omp parallel num_threads(4)
  {int id=omp_get_thread_num();char*p=b+N/4*id;__m512i z=_mm512_setzero_si512();for(size_t i=0;i<N/4;i+=128){z=_mm512_xor_si512(z,_mm512_load_si512(p+i));z=_mm512_xor_si512(z,_mm512_load_si512(p+i+64));}__asm__ volatile(""::"x"(z));}
  t=omp_get_wtime()-t;if(omp_get_wtime()-tl>0.25){printf(" %.0f",N/t/1e9);tl=omp_get_wtime();}if(us)usleep(us);}printf("\n");fflush(stdout);}}
