#define _GNU_SOURCE
// lab: データを1回だけ読み、kernels[]をランダムな順に交互に測る。 lab FILE REPS PATTERN [thp]
// 測るたびに前後でメモリの速さを調べ、速い状態(FAST)と遅い状態(SLOW)に分けて集計する。環境変数CHは動的に配る行数
#include "lab.h"
#include <omp.h>
#include <cblas.h>
#include <sys/mman.h>
#include <fnmatch.h>
#include "../src/bench_common.h"
static int cmp(const void*a,const void*b){double x=*(double*)a,y=*(double*)b;return (x>y)-(x<y);}
static void*huge(size_t b){size_t s=(b+(4u<<20))&~((2u<<20)-1);void*p;if(posix_memalign(&p,2u<<20,s))abort();madvise(p,s,MADV_HUGEPAGE);return p;}
static void thp(lineitem_t*li){long n=li->n;double*p=huge(n*8+64),*d=huge(n*8+64),*q=huge(n*8+64);uint8_t*o=huge(n+64);
 #pragma omp parallel for schedule(static)
 for(long b=0;b<(n+65535)/65536;b++){long i=b*65536,m=n-i<65536?n-i:65536;memcpy(p+i,li->price+i,m*8);memcpy(d+i,li->discount+i,m*8);memcpy(q+i,li->quantity+i,m*8);memcpy(o+i,li->date_ok+i,m);}
 lineitem_free(li);li->price=p;li->discount=d;li->quantity=q;li->date_ok=o;}
static long CH;static double*part;
static double run(const kern_t*k,const lineitem_t*li,double**bx,double**by,long*cnt){double sum=0;long c=0;
 if(CH&&k->block){long nc=(li->n+CH-1)/CH;
  #pragma omp parallel for schedule(dynamic,1) reduction(+:c)
  for(long q=0;q<nc;q++){int t=omp_get_thread_num();double*x=bx[t],*y=by[t],s=0;long lo=q*CH,hi=lo+CH<li->n?lo+CH:li->n;for(long i=lo;i<hi;i+=k->block){long m=hi-i<k->block?hi-i:k->block;long r=k->f(li->price+i,li->discount+i,li->quantity+i,li->date_ok+i,m,x,y);c+=r;s+=cblas_ddot(r,x,1,y,1);}part[q]=s;}
  for(long q=0;q<nc;q++)sum+=part[q];*cnt=c;return sum;}
 #pragma omp parallel reduction(+:sum,c)
 {int t=omp_get_thread_num(),nt=omp_get_num_threads();long lo=(long)((__int128)li->n*t/nt)&~63L,hi=t==nt-1?li->n:(long)((__int128)li->n*(t+1)/nt)&~63L;
  long B=k->block?k->block:hi-lo;double*x=bx[t],*y=by[t];
  for(long i=lo;i<hi;i+=B){long m=hi-i<B?hi-i:B;long r=k->f(li->price+i,li->discount+i,li->quantity+i,li->date_ok+i,m,x,y);c+=r;if(r>0)sum+=cblas_ddot(r,x,1,y,1);}}
 *cnt=c;return sum;}
const uint8_t*LAB_ok;const double*LAB_p,*LAB_d,*LAB_q;long LAB_n;
static double probe(const lineitem_t*li){static int k;long m=li->n/8/16*16;const double*c[]={li->quantity,li->price,li->discount};const double*p=c[k%3]+(k/3%8)*m;k++;double t=now_sec();
 #pragma omp parallel
 {int id=omp_get_thread_num(),nt=omp_get_num_threads();__m512d z=_mm512_setzero_pd();for(long i=m*id/nt/16*16;i<m*(id+1)/nt/16*16;i+=16){z=_mm512_add_pd(z,_mm512_loadu_pd(p+i));z=_mm512_add_pd(z,_mm512_loadu_pd(p+i+8));}__asm__ volatile(""::"x"(z));}
 return m*8/(now_sec()-t)/1e9;}
int main(int ac,char**av){lineitem_t li;double t0=now_sec();lineitem_load(av[1],&li);int reps=atoi(av[2]);const char*pat=ac>3?av[3]:"*";int h=ac>4;CH=getenv("CH")?atol(getenv("CH")):0;part=malloc(li.n/64*8+64);if(h)thp(&li);
 LAB_ok=li.date_ok;LAB_p=li.price;LAB_d=li.discount;LAB_q=li.quantity;LAB_n=li.n;
 int nt=omp_get_max_threads();double*bx[256],*by[256];for(int t=0;t<nt;t++){bx[t]=huge(li.n/nt*8+4096);by[t]=huge(li.n/nt*8+4096);}
 printf("# n=%ld threads=%d thp=%d load %.0fms\n",li.n,nt,h,(now_sec()-t0)*1e3);
 double*T[256];double S[256];long C[256];int K=0;while(kernels[K].name)K++;

 double*G[2][256];int N[2][256]={{0}};int L[256],nl=0;for(int k=0;k<K;k++){for(int g=0;g<2;g++)G[g][k]=malloc(reps*8);if(!fnmatch(pat,kernels[k].name,FNM_EXTMATCH))L[nl++]=k;}
 int small=li.n<5000000;srand(1);double pr=probe(&li);
 for(int r=-1;r<reps;r++){for(int a=nl-1;a>0;a--){int b=rand()%(a+1),q=L[a];L[a]=L[b];L[b]=q;}
  for(int a=0;a<nl;a++){int k=L[a];double t0=now_sec();S[k]=run(&kernels[k],&li,bx,by,&C[k]);double t=now_sec()-t0;double p2=small?99:probe(&li);if(small)pr=99;
   int g=pr>47&&p2>47?0:pr<42&&p2<42?1:-1;pr=p2;if(r>=0&&g>=0)G[g][k][N[g][k]++]=t;}}
 double ex=li.hdr.q6_revenue_e4/1e4;(void)T;
 for(int k=0;k<K;k++){if(fnmatch(pat,kernels[k].name,FNM_EXTMATCH))continue;printf("%-16s",kernels[k].name);for(int g=0;g<2;g++){int m=N[g][k];double*v=G[g][k];qsort(v,m,8,cmp);if(m)printf(" | %s n=%-3d med %7.3f p25 %7.3f min %7.3f",g?"SLOW":"FAST",m,v[m/2]*1e3,v[m/4]*1e3,v[0]*1e3);else printf(" | %s n=0",g?"SLOW":"FAST");}
  printf(" %s\n",__builtin_fabs(S[k]-ex)>=1e-9*ex&&C[k]>=0?"BAD":C[k]<0?"(memory only)":C[k]!=li.hdr.q6_rows?"ok (sum; padded rows)":"ok");}
}
