// 列ごとの必要ライン取得時間: ヒント x ブロック x ペア先読み。全変種を交互にR回、p25と最小を出す
#define _GNU_SOURCE
#include "lab.h"
#include <omp.h>
#include <sys/mman.h>
#include "../src/bench_common.h"
static int cmp(const void*a,const void*b){double x=*(double*)a,y=*(double*)b;return (x>y)-(x<y);}
static void*huge(size_t b){size_t s=(b+(4u<<20))&~((2u<<20)-1);void*p;posix_memalign(&p,2u<<20,s);madvise(p,s,MADV_HUGEPAGE);return p;}
int main(int ac,char**av){lineitem_t li;lineitem_load("../data/lineitem_sf10.bin",&li);long n=li.n&~63L;int R=atoi(av[1]);
 double*src[3]={li.discount,li.quantity,li.price},*col[3];for(int q=0;q<3;q++){col[q]=huge(n*8);
 #pragma omp parallel for
 for(long i=0;i<n;i+=4096)memcpy(col[q]+i,src[q]+i,(n-i<4096?n-i:4096)*8);}
 const char*hn[]={"T0","T1","T2"},*cn[]={"disc","qty","price"};long BK[]={8192,32768,131072};
 static uint32_t*L[4][3];static long*S[4][3];
 #pragma omp parallel num_threads(4)
 {int t=omp_get_thread_num();long lo=(n*t/4)&~131071L,hi=t==3?n:(n*(t+1)/4)&~131071L;for(int q=0;q<3;q++){L[t][q]=malloc((hi-lo)/8*4+64);S[t][q]=malloc(((hi-lo)/8192+3)*8);long k=0,b=0;
  for(long i=lo;i<hi;i+=8){if((i-lo)%8192==0)S[t][q][b++]=k;int m=0;for(int r=0;r<8;r++){int x=li.date_ok[i+r];if(q>0)x=x&&li.discount[i+r]>=.05&&li.discount[i+r]<=.07;if(q>1)x=x&&li.quantity[i+r]<24;m|=x;}if(m)L[t][q][k++]=i/8;}S[t][q][b++]=k;S[t][q][b]=-1;}}
 double*T=malloc(sizeof(double)*R*3*3*3*7);
 #define IX(q,h,b,p,r) T[((((q)*3+(h))*3+(b))*7+(p))*R+(r)]
 for(int r=-1;r<R;r++)for(int q=0;q<3;q++)for(int h=0;h<3;h++)for(int b=0;b<3;b++)for(int p=0;p<7;p++){if((p==3||p==4)&&(h||b))continue;if(p==1)continue;double t0=now_sec();
  #pragma omp parallel num_threads(4)
  {int t=omp_get_thread_num();uint32_t*l=L[t][q];long*s=S[t][q];const double*c=col[q];int step=BK[b]/8192;__m512d z=_mm512_setzero_pd();
   for(long x=0;s[x+1]!=-1&&s[x]!=-1;){long y=x;while(y<x+step&&s[y+1]!=-1)y++;long a=s[x],e=s[y];x=y;
    #define LOOP(H) if(!p)for(long k=a;k<e;k++)_mm_prefetch((char*)(c+(long)l[k]*8),H);else{uint32_t pv=~0u;for(long k=a;k<e;k++){uint32_t g=l[k]>>1;_mm_prefetch((char*)(c+(long)(g==pv?l[a]:l[k])*8),H);pv=g;}}
    if(p>=2){long B0=e>a?(l[a]*8L)&~(BK[b]-1):0;int H=h;
     #define PP(ad) do{if(H==0)_mm_prefetch((char*)(ad),_MM_HINT_T0);else if(H==1)_mm_prefetch((char*)(ad),_MM_HINT_T1);else _mm_prefetch((char*)(ad),_MM_HINT_T2);}while(0)
     if(p==2)for(long k=e;k-->a;)PP(c+(long)l[k]*8);
     if(p==3||p==5){long i0=l[a]*8L&~8191L,i1=(l[e-1]*8L|8191)+1;if(i1>n)i1=n&~31L;if(p==5)for(long i=i0;i<i1;i+=8)PP(c+i);for(long i=i0;i<i1;i+=32){z=_mm512_add_pd(z,_mm512_loadu_pd(c+i));z=_mm512_add_pd(z,_mm512_loadu_pd(c+i+8));z=_mm512_add_pd(z,_mm512_loadu_pd(c+i+16));z=_mm512_add_pd(z,_mm512_loadu_pd(c+i+24));}if(a==e&&s[x+1]==-1)break;continue;}
     if(p==6){static __thread uint32_t tmp[8][131072/8/8+16];int w[8]={0};for(long k=a;k<e;k++){int o=(l[k]>>3)&7;tmp[o][w[o]++]=l[k];}for(int o=0;o<8;o++)for(int k=0;k<w[o];k++)PP(c+(long)tmp[o][k]*8);}
     (void)B0;}
    else if(h==0)LOOP(_MM_HINT_T0) else if(h==1)LOOP(_MM_HINT_T1) else LOOP(_MM_HINT_T2)
    for(long k=a;k<e;k++)z=_mm512_add_pd(z,_mm512_loadu_pd(c+(long)l[k]*8));if(a==e&&s[x+1]==-1)break;}
   __asm__ volatile(""::"x"(z));}
  if(r>=0)IX(q,h,b,p,r)=now_sec()-t0;}
 for(int q=0;q<3;q++){long c=0;for(int t=0;t<4;t++){long k=0;while(S[t][q][k+1]!=-1)k++;c+=S[t][q][k];}printf("%s: %ld lines (%.0f MB)\n",cn[q],c,c*64e-6);
  const char*pn[]={"asc","pair","desc","seq-all","noprefetch","seq-all+pf","interleave8"};
  for(int p=0;p<7;p++)for(int h=0;h<3;h++){if(p==1||((p==3||p==4)&&h))continue;printf("  %-12s%s",pn[p],hn[h]);for(int b=0;b<3;b++){if((p==3||p==4)&&b)continue;double*v=&IX(q,h,b,p,0);qsort(v,R,8,cmp);printf("  %6ldK: p25 %6.3f min %6.3f",BK[b]/1024,v[R/4]*1e3,v[0]*1e3);}printf("\n");}}}
