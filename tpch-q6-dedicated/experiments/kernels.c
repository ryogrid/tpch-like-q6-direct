#include "lab.h"
static const uint16_t IOTA[32] __attribute__((aligned(64)))={0,8,16,24,32,40,48,56,64,72,80,88,96,104,112,120,128,136,144,152,160,168,176,184,192,200,208,216,224,232,240,248};
#define A const double*restrict price,const double*restrict disc,const double*restrict qty,const uint8_t*restrict ok,long n,double*restrict px,double*restrict pd
static long scalar_branch(A){long k=0;for(long i=0;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}return k;}
static long scalar_nobranch(A){long k=0;for(long i=0;i<n;i++){px[k]=price[i];pd[k]=disc[i];k+=(ok[i]!=0)&(disc[i]>=0.05)&(disc[i]<=0.07)&(qty[i]<24.0);}return k;}
#define C5 const __m512d lo=_mm512_set1_pd(0.05),hi=_mm512_set1_pd(0.07),q24=_mm512_set1_pd(24.0)
#define TAIL for(;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}
static long simd_all(A){C5;long k=0,i=0;for(;i+8<=n;i+=8){__m512d d=_mm512_loadu_pd(disc+i);__mmask8 m=_mm_test_epi8_mask(_mm_loadl_epi64((void*)(ok+i)),_mm_set1_epi8(-1));
 m=_mm512_mask_cmp_pd_mask(m,d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);m=_mm512_mask_cmp_pd_mask(m,_mm512_loadu_pd(qty+i),q24,_CMP_LT_OQ);
 _mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+i)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,d));k+=_mm_popcnt_u32(m);}TAIL return k;}
// 64行ずつ日付を見て、残りがある8行だけ次の列を読む
static long simd_skip(A){C5;long k=0,i=0;for(;i+64<=n;i+=64){uint64_t w=_mm512_test_epi8_mask(_mm512_loadu_si512(ok+i),_mm512_set1_epi8(-1));if(!w)continue;
 for(int g=0;g<64;g+=8){__mmask8 m=w>>g;if(!m)continue;long j=i+g;__m512d d=_mm512_loadu_pd(disc+j);m=_mm512_mask_cmp_pd_mask(m,d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);if(!m)continue;
  m=_mm512_mask_cmp_pd_mask(m,_mm512_loadu_pd(qty+j),q24,_CMP_LT_OQ);if(!m)continue;
  _mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+j)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,d));k+=_mm_popcnt_u32(m);}}TAIL return k;}
// 日付だけ省き、残り2条件は分岐なしで判定
static long simd_skip1(A){C5;long k=0,i=0;for(;i+64<=n;i+=64){uint64_t w=_mm512_test_epi8_mask(_mm512_loadu_si512(ok+i),_mm512_set1_epi8(-1));if(!w)continue;
 for(int g=0;g<64;g+=8){__mmask8 m=w>>g;if(!m)continue;long j=i+g;__m512d d=_mm512_loadu_pd(disc+j);m=_mm512_mask_cmp_pd_mask(m,d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);
  m=_mm512_mask_cmp_pd_mask(m,_mm512_loadu_pd(qty+j),q24,_CMP_LT_OQ);if(!m)continue;
  _mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+j)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,d));k+=_mm_popcnt_u32(m);}}TAIL return k;}
// 段階ごとに「残った8行組」の一覧を作り、次の列を先読みする
#define PF(p) _mm_prefetch((const char*)(p),PFH)
#define STAGED(NAME,PFH_) static long NAME(A){enum{PFH=PFH_};C5;uint32_t idx[8192+8];uint8_t mk[8192+8];long c1=0,k=0,i=0;long e=n&~63L;\
 for(;i<e;i+=64){uint64_t w=_mm512_test_epi8_mask(_mm512_loadu_si512(ok+i),_mm512_set1_epi8(-1));while(w){int g=_tzcnt_u64(w)>>3;long j=(i>>3)+g;idx[c1]=j;mk[c1]=w>>(g*8);c1++;PF(disc+j*8);w&=~(0xffull<<(g*8));}}\
 long c2=0;for(long a=0;a<c1;a++){long j=idx[a];__m512d d=_mm512_loadu_pd(disc+j*8);__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);idx[c2]=j;mk[c2]=m;PF(qty+j*8);c2+=m!=0;}\
 long c3=0;for(long a=0;a<c2;a++){long j=idx[a];__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],_mm512_loadu_pd(qty+j*8),q24,_CMP_LT_OQ);idx[c3]=j;mk[c3]=m;PF(price+j*8);c3+=m!=0;}\
 for(long a=0;a<c3;a++){long j=idx[a];__mmask8 m=mk[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+j*8)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(disc+j*8)));k+=_mm_popcnt_u32(m);}\
 TAIL return k;}
STAGED(staged_t0,_MM_HINT_T0)
STAGED(staged_nta,_MM_HINT_NTA)

// ---- 第2世代: 一覧作りもベクトル化。H1,H2,H3 = discount, quantity, price の先読みヒント(-1は先読みなし)
#define PFX(p,H) do{ if((H)==1)_mm_prefetch((const char*)(p),_MM_HINT_T0); else if((H)==2)_mm_prefetch((const char*)(p),_MM_HINT_T1); else if((H)==3)_mm_prefetch((const char*)(p),_MM_HINT_T2);}while(0)
#define MAXG (262144/8+16)
static inline __attribute__((always_inline)) long st1(const uint8_t*ok,long e,uint32_t*idx,uint8_t*mk,const double*disc,int H){
 long c=0;const __m256i step=_mm256_set1_epi32(8);__m256i base=_mm256_setr_epi32(0,1,2,3,4,5,6,7);
 for(long i=0;i<e;i+=64){__m512i v=_mm512_loadu_si512(ok+i);uint64_t w=_mm512_test_epi8_mask(v,v);__mmask8 nz=_mm512_test_epi64_mask(v,v);
  _mm256_storeu_si256((void*)(idx+c),_mm256_maskz_compress_epi32(nz,base));_mm_storel_epi64((void*)(mk+c),_mm_maskz_compress_epi8(nz,_mm_cvtsi64_si128(w)));
  if(H)for(unsigned z=nz;z;z&=z-1)PFX(disc+i+8*_tzcnt_u32(z),H);
  c+=_mm_popcnt_u32(nz);base=_mm256_add_epi32(base,step);}
 return c;}
static inline __attribute__((always_inline)) long gen2(A,int H1,int H2,int H3){C5;static __thread uint32_t idx[MAXG];static __thread uint8_t mk[MAXG];long e=n&~63L,i=e,k=0;
 long c1=st1(ok,e,idx,mk,disc,H1),c2=0,c3=0;
 for(long a=0;a<c1;a++){long j=idx[a];__m512d d=_mm512_loadu_pd(disc+j*8);__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);idx[c2]=j;mk[c2]=m;if(H2<0){if(m)PFX(qty+j*8,-H2);}else PFX(qty+j*8,H2);c2+=m!=0;}
 for(long a=0;a<c2;a++){long j=idx[a];__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],_mm512_loadu_pd(qty+j*8),q24,_CMP_LT_OQ);idx[c3]=j;mk[c3]=m;if(H3<0){if(m)PFX(price+j*8,-H3);}else PFX(price+j*8,H3);c3+=m!=0;}
 for(long a=0;a<c3;a++){long j=idx[a];__mmask8 m=mk[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+j*8)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(disc+j*8)));k+=_mm_popcnt_u32(m);}
 TAIL return k;}
// 先読みは次の段の先頭でまとめて出す(残った行だけ)
static inline __attribute__((always_inline)) long gen3(A,int H1,int H2,int H3){C5;static __thread uint32_t idx[MAXG];static __thread uint8_t mk[MAXG];long e=n&~63L,i=e,k=0;
 long c1=st1(ok,e,idx,mk,disc,0),c2=0,c3=0;
 for(long a=0;a<c1;a++)PFX(disc+(long)idx[a]*8,H1);
 for(long a=0;a<c1;a++){long j=idx[a];__m512d d=_mm512_loadu_pd(disc+j*8);__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);idx[c2]=j;mk[c2]=m;c2+=m!=0;}
 for(long a=0;a<c2;a++)PFX(qty+(long)idx[a]*8,H2);
 for(long a=0;a<c2;a++){long j=idx[a];__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],_mm512_loadu_pd(qty+j*8),q24,_CMP_LT_OQ);idx[c3]=j;mk[c3]=m;c3+=m!=0;}
 for(long a=0;a<c3;a++)PFX(price+(long)idx[a]*8,H3);
 for(long a=0;a<c3;a++){long j=idx[a];__mmask8 m=mk[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+j*8)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(disc+j*8)));k+=_mm_popcnt_u32(m);}
 TAIL return k;}
#define G2(N,a,b,c) static long N(A){return gen2(price,disc,qty,ok,n,px,pd,a,b,c);}
#define G3(N,a,b,c) static long N(A){return gen3(price,disc,qty,ok,n,px,pd,a,b,c);}
G2(g2_000,0,0,0) G2(g2_111,1,1,1) G2(g2_222,2,2,2) G2(g2_333,3,3,3) G2(g2_1bb,1,-1,-1) G2(g2_2bb,2,-2,-2) G2(g2_011,0,1,1) G2(g2_022,0,2,2)
G3(g3_111,1,1,1) G3(g3_222,2,2,2) G3(g3_333,3,3,3) G3(g3_011,0,1,1)

// ---- 第3世代: 計算しながら次の段の先読みを出す。不要な行は分岐せずダミーの番地に向ける
#define SEL(m,p) ({const void*_q=(p);const void*_z=dummy;__asm__("test %1,%1\n\tcmovz %2,%0":"+r"(_q):"r"((unsigned)(m)),"r"(_z):"cc");_q;})
static inline __attribute__((always_inline)) long gen4(A,int H1,int H2,int H3){C5;static __thread uint32_t idx[MAXG];static __thread uint8_t mk[MAXG];const void*dummy=mk;long e=n&~63L,i=e,k=0;
 long c1=st1(ok,e,idx,mk,disc,0),c2=0,c3=0;
 for(long a=0;a<c1;a++)PFX(disc+(long)idx[a]*8,H1);
 for(long a=0;a<c1;a++){long j=idx[a];__m512d d=_mm512_loadu_pd(disc+j*8);__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);idx[c2]=j;mk[c2]=m;PFX(SEL(m,qty+j*8),H2);c2+=m!=0;}
 for(long a=0;a<c2;a++){long j=idx[a];__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],_mm512_loadu_pd(qty+j*8),q24,_CMP_LT_OQ);idx[c3]=j;mk[c3]=m;PFX(SEL(m,price+j*8),H3);c3+=m!=0;}
 for(long a=0;a<c3;a++){long j=idx[a];__mmask8 m=mk[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+j*8)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(disc+j*8)));k+=_mm_popcnt_u32(m);}
 TAIL return k;}
// 小ブロックをずらして重ねる: ブロックbの段2を計算する間にb+1の割引率、b-1の価格... を取りに行かせる
static inline __attribute__((always_inline)) long pipe(A,long BK,int H){C5;enum{Q=4};static __thread uint32_t I[Q][MAXG];static __thread uint8_t M[Q][MAXG];const void*dummy=M;long e=n&~63L,i=e,k=0;long nb=(e+BK-1)/BK,cnt[Q]={0};
 for(long b=0;b<nb+3;b++){
  if(b<nb){int s=b&3;long o=b*BK,m=e-o<BK?e-o:BK;long c=cnt[s]=st1(ok+o,m,I[s],M[s],disc,0);for(long a=0;a<c;a++){I[s][a]+=o/8;PFX(disc+(long)I[s][a]*8,H);}}
  if(b>=1&&b-1<nb){int s=(b-1)&3;long c=0;uint32_t*idx=I[s];uint8_t*mk=M[s];for(long a=0;a<cnt[s];a++){long j=idx[a];__m512d d=_mm512_loadu_pd(disc+j*8);__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],d,lo,_CMP_GE_OQ);m=_mm512_mask_cmp_pd_mask(m,d,hi,_CMP_LE_OQ);idx[c]=j;mk[c]=m;PFX(SEL(m,qty+j*8),H);c+=m!=0;}cnt[s]=c;}
  if(b>=2&&b-2<nb){int s=(b-2)&3;long c=0;uint32_t*idx=I[s];uint8_t*mk=M[s];for(long a=0;a<cnt[s];a++){long j=idx[a];__mmask8 m=_mm512_mask_cmp_pd_mask(mk[a],_mm512_loadu_pd(qty+j*8),q24,_CMP_LT_OQ);idx[c]=j;mk[c]=m;PFX(SEL(m,price+j*8),H);c+=m!=0;}cnt[s]=c;}
  if(b>=3&&b-3<nb){int s=(b-3)&3;uint32_t*idx=I[s];uint8_t*mk=M[s];for(long a=0;a<cnt[s];a++){long j=idx[a];__mmask8 m=mk[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(price+j*8)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_loadu_pd(disc+j*8)));k+=_mm_popcnt_u32(m);}}
 }
 TAIL return k;}
#define G4(N,a,b,c) static long N(A){return gen4(price,disc,qty,ok,n,px,pd,a,b,c);}
#define GP(N,B,H) static long N(A){return pipe(price,disc,qty,ok,n,px,pd,B,H);}
G4(g4_111,1,1,1) G4(g4_222,2,2,2) G4(g4_333,3,3,3) G4(g4_211,2,1,1)
GP(p1_512,512,1) GP(p1_1k,1024,1) GP(p1_2k,2048,1) GP(p1_4k,4096,1) GP(p2_1k,1024,2) GP(p2_2k,2048,2) GP(p2_4k,4096,2) GP(p2_8k,8192,2) G4(g4_233,2,3,3) G4(g4_133,1,3,3) G3(g3_133,1,3,3) G3(g3_233,2,3,3) GP(p3_16k,16384,3) GP(p3_4k,4096,3) GP(p3_8k,8192,3)

// ---- 第4世代: 段2と段3を8組ずつまとめて判定し、マスクと番号を一度に詰める。BLK行ずつ、残った組だけを次の列へ
#define CMP2(t) ({long j_=idx[a+t];__m512d d_=_mm512_load_pd(disc+j_*8);(unsigned)_mm512_mask_cmp_pd_mask(_mm512_cmp_pd_mask(d_,lo,_CMP_GE_OQ),d_,hi,_CMP_LE_OQ);})
#define CMP1(t) ((unsigned)_mm512_cmp_pd_mask(_mm512_load_pd(qty+(long)idx[a+t]*8),q24,_CMP_LT_OQ))
#define CMP8(C) _mm512_kunpackd(_mm512_kunpackw(_mm512_kunpackb(C(7),C(6)),_mm512_kunpackb(C(5),C(4))),_mm512_kunpackw(_mm512_kunpackb(C(3),C(2)),_mm512_kunpackb(C(1),C(0))))
#define STAGE8(C,NXT,HH) do{long c=0,pf=0;_mm_storel_epi64((void*)(mk+cn),_mm_setzero_si128());for(long a=0;a<8;a++)idx[cn+a]=idx[0];\
  for(long a=0;a<cn;){long ae=a+128<cn?a+128:cn;for(;a<ae;a+=8){__m128i mm=_mm_loadl_epi64((void*)(mk+a));uint64_t w=CMP8(C);mm=_mm_and_si128(mm,_mm_cvtsi64_si128(w));__mmask8 nz=_mm_test_epi8_mask(mm,mm);\
   __m256i ii=_mm256_loadu_si256((void*)(idx+a));_mm256_storeu_si256((void*)(idx+c),_mm256_maskz_compress_epi32(nz,ii));_mm_storel_epi64((void*)(mk+c),_mm_maskz_compress_epi8(nz,mm));c+=_mm_popcnt_u32(nz);}\
   for(;pf<c;pf++)PFX(NXT+(long)idx[pf]*8,HH);}cn=c;}while(0)
static inline __attribute__((always_inline)) long gen5(A,int H1,int H2,int H3){C5;static __thread uint32_t idx[MAXG];static __thread uint8_t mk[MAXG];long e=n&~63L,i=e,k=0;
 long cn=st1(ok,e,idx,mk,disc,0);
 for(long a=0;a<cn;a++)PFX(disc+(long)idx[a]*8,H1);
 STAGE8(CMP2,qty,H2);STAGE8(CMP1,price,H3);
 for(long a=0;a<cn;a++){long j=idx[a];__mmask8 m=mk[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(price+j*8)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(disc+j*8)));k+=_mm_popcnt_u32(m);}
 TAIL return k;}
#define G5(N,a,b,c) static long N(A){return gen5(price,disc,qty,ok,n,px,pd,a,b,c);}
G5(g5_111,1,1,1) G5(g5_133,1,3,3) G5(g5_333,3,3,3)

// ---- 第5世代: ポート5の仕事を減らす。番号は16ビット(ブロック内の行番号)、割引率は整数の引き算+比較1回、マスクはkmovbで直接メモリへ
static __thread uint16_t R6[65536/8+64] __attribute__((aligned(64)));static __thread uint8_t M6[65536/8+64] __attribute__((aligned(64))),T6[65536/8+64] __attribute__((aligned(64)));
// t[a..]のマスクで R,M を詰める。戻り値は書き込み後の件数
static inline __attribute__((always_inline)) long pack6(uint16_t*R,uint8_t*M,const uint8_t*T,long a,long ae,long c,int andm){
 for(;a<ae;a+=64){__m512i t=_mm512_load_si512(T+a);if(andm)t=_mm512_and_si512(t,_mm512_loadu_si512(M+a));uint64_t v=ae-a>=64?~0ull:_bzhi_u64(~0ull,ae-a);uint64_t nz=_mm512_mask_test_epi8_mask(v,t,t);
  __m512i r0=_mm512_loadu_si512(R+a),r1=_mm512_loadu_si512(R+a+32);uint32_t n0=nz,n1=nz>>32;long c1=c+_mm_popcnt_u32(n0);
  _mm512_storeu_si512(R+c,_mm512_maskz_compress_epi16(n0,r0));_mm512_storeu_si512(R+c1,_mm512_maskz_compress_epi16(n1,r1));
  _mm512_storeu_si512(M+c,_mm512_maskz_compress_epi8(nz,t));c=c1+_mm_popcnt_u32(n1);}
 return c;}
static inline __attribute__((always_inline)) long gen6(A,int H1,int H2,int H3,long CK){
 uint16_t*R=R6;uint8_t*M=M6,*T=T6;long e=n&~63L,i=e,k=0,g=e/8;
 for(long b=0;b<e;b+=64){__m512i v=_mm512_load_si512(ok+b);_store_mask64((__mmask64*)(T+b/8),_mm512_test_epi8_mask(v,v));}
 long c=0;{__m512i r0=_mm512_load_si512(IOTA),r1=_mm512_add_epi16(r0,_mm512_set1_epi16(256)),st=_mm512_set1_epi16(512);
  for(long a=0;a<g;a+=64){__m512i t=_mm512_load_si512(T+a);uint64_t v=g-a>=64?~0ull:_bzhi_u64(~0ull,g-a);uint64_t nz=_mm512_mask_test_epi8_mask(v,t,t);uint32_t n0=nz,n1=nz>>32;long c1=c+_mm_popcnt_u32(n0);
   _mm512_storeu_si512(R+c,_mm512_maskz_compress_epi16(n0,r0));_mm512_storeu_si512(R+c1,_mm512_maskz_compress_epi16(n1,r1));_mm512_storeu_si512(M+c,_mm512_maskz_compress_epi8(nz,t));c=c1+_mm_popcnt_u32(n1);
   r0=_mm512_add_epi16(r0,st);r1=_mm512_add_epi16(r1,st);}}
 for(long a=0;a<c;a++)PFX(disc+R[a],H1);
 const __m512i hib=_mm512_castpd_si512(_mm512_set1_pd(0.07)),rng=_mm512_sub_epi64(hib,_mm512_castpd_si512(_mm512_set1_pd(0.05)));const __m512d q24=_mm512_set1_pd(24.0);
 long cn=c,pf=0;c=0;
 for(long a=0;a<cn;a+=CK){long ae=a+CK<cn?a+CK:cn;
  for(long x=a;x<ae;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmple_epu64_mask(_mm512_sub_epi64(hib,_mm512_load_si512(disc+R[x])),rng));
  c=pack6(R,M,T,a,ae,c,1);for(;pf<c;pf++)PFX(qty+R[pf],H2);}
 cn=c;c=0;pf=0;
 for(long a=0;a<cn;a+=CK){long ae=a+CK<cn?a+CK:cn;
  for(long x=a;x<ae;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmp_pd_mask(q24,_mm512_load_pd(qty+R[x]),_CMP_GT_OQ));
  c=pack6(R,M,T,a,ae,c,1);for(;pf<c;pf++)PFX(price+R[pf],H3);}
 for(long a=0;a<c;a++){long j=R[a];__mmask8 m=M[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(price+j)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(disc+j)));k+=_mm_popcnt_u32(m);}
 for(;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}
 return k;}
#define G6(N,a,b,c,CK) static long N(A){return gen6(price,disc,qty,ok,n,px,pd,a,b,c,CK);}
G6(g6_111,1,1,1,128) G6(g6_133,1,3,3,128) G6(g6_333,3,3,3,128) G6(g6_111L,1,1,1,65536) G6(g6_111s,1,1,1,64) G6(g6_133L,1,3,3,65536)
// 帯域の目安
static inline __m512d rd(const double*p,long n){__m512d a=_mm512_setzero_pd(),b=a,c=a,d=a;for(long i=0;i+32<=n;i+=32){a=_mm512_add_pd(a,_mm512_loadu_pd(p+i));b=_mm512_add_pd(b,_mm512_loadu_pd(p+i+8));c=_mm512_add_pd(c,_mm512_loadu_pd(p+i+16));d=_mm512_add_pd(d,_mm512_loadu_pd(p+i+24));}return _mm512_add_pd(_mm512_add_pd(a,b),_mm512_add_pd(c,d));}

// 下限: 必要なラインの一覧を先に作っておき、取りに行くだけ(判定なし)。8K行のブロックごと
static const uint8_t*fl_ok;static uint16_t*fl_l[3];static uint32_t*fl_c[3];
static inline __attribute__((always_inline)) long floorB(A,int H){enum{B=8192};
 if(__atomic_load_n(&fl_ok,__ATOMIC_ACQUIRE)==0){
  #pragma omp critical
  if(!fl_ok){long N=1L<<26;for(int q=0;q<3;q++){fl_l[q]=malloc(N/8*2);fl_c[q]=calloc(N/B+1,4);}
   // 先頭ブロックの番地を基準にするため、price等の先頭はlabがok配列の先頭と揃えて渡す
   extern const uint8_t*LAB_ok;extern const double*LAB_p,*LAB_d,*LAB_q;extern long LAB_n;
   for(long g=0;g*8+8<=LAB_n;g++){unsigned m=0,m2=0,m3=0;for(int r=0;r<8;r++){long i=g*8+r;int x=LAB_ok[i];m|=x;x=x&&LAB_d[i]>=.05&&LAB_d[i]<=.07;m2|=x;x=x&&LAB_q[i]<24;m3|=x;}long b=g*8/B;unsigned mm[3]={m,m2,m3};for(int q=0;q<3;q++)if(mm[q])fl_l[q][b*B/8+fl_c[q][b]++]=g*8%B;}
   __atomic_store_n(&fl_ok,LAB_ok,__ATOMIC_RELEASE);}}
 const double*col[3]={disc,qty,price};__m512d z=_mm512_setzero_pd();long b=(ok-fl_ok)/B;
 z=rd((const double*)ok,n/8);
 for(int q=0;q<3;q++){const uint16_t*l=fl_l[q]+b*B/8;long c=fl_c[q][b];const double*p=col[q];for(long k=0;k<c;k++)PFX(p+l[k],H);for(long k=0;k<c;k++)z=_mm512_add_pd(z,_mm512_loadu_pd(p+l[k]));}
 px[0]=_mm512_reduce_add_pd(z);return -(1L<<40);}
static long floor_T0(A){return floorB(price,disc,qty,ok,n,px,pd,1);}
static long floor_T1(A){return floorB(price,disc,qty,ok,n,px,pd,2);}
static long floor_no(A){return floorB(price,disc,qty,ok,n,px,pd,0);}
G6(g6_000L,0,0,0,65536) G6(g6_011L,0,1,1,65536) G6(g6_100L,1,0,0,65536) G6(g6_110L,1,1,0,65536) G6(g6_113L,1,1,3,65536)

// ---- 第6世代: 4段をブロック1つずつずらして重ねる。どの段も、1周前に先読みした列だけを読む
typedef struct{uint16_t R[16384/8+64];uint8_t M[16384/8+64];long c,o;}slot_t;
static inline __attribute__((always_inline)) long pipe6(A,long BK,int H1,int H2,int H3){static __thread slot_t S[4] __attribute__((aligned(64)));uint8_t*T=T6;long e=n&~63L,i=e,k=0,nb=(e+BK-1)/BK;
 const __m512i hib=_mm512_castpd_si512(_mm512_set1_pd(0.07)),rng=_mm512_sub_epi64(hib,_mm512_castpd_si512(_mm512_set1_pd(0.05))),st=_mm512_set1_epi16(512);const __m512d q24=_mm512_set1_pd(24.0);
 for(long b=0;b<nb+3;b++){
  if(b<nb){slot_t*s=&S[b&3];long o=s->o=b*BK,g=(e-o<BK?e-o:BK)/8;const uint8_t*okb=ok+o;for(long x=0;x<g*8;x+=64){__m512i v=_mm512_load_si512(okb+x);_store_mask64((__mmask64*)(T+x/8),_mm512_test_epi8_mask(v,v));}
   long c=0;__m512i r0=_mm512_load_si512(IOTA),r1=_mm512_add_epi16(r0,_mm512_set1_epi16(256));
   for(long a=0;a<g;a+=64){__m512i t=_mm512_load_si512(T+a);uint64_t v=g-a>=64?~0ull:_bzhi_u64(~0ull,g-a);uint64_t nz=_mm512_mask_test_epi8_mask(v,t,t);uint32_t n0=nz,n1=nz>>32;long c1=c+_mm_popcnt_u32(n0);
    _mm512_storeu_si512(s->R+c,_mm512_maskz_compress_epi16(n0,r0));_mm512_storeu_si512(s->R+c1,_mm512_maskz_compress_epi16(n1,r1));_mm512_storeu_si512(s->M+c,_mm512_maskz_compress_epi8(nz,t));c=c1+_mm_popcnt_u32(n1);r0=_mm512_add_epi16(r0,st);r1=_mm512_add_epi16(r1,st);}
   s->c=c;const double*d=disc+o;for(long a=0;a<c;a++)PFX(d+s->R[a],H1);}
  if(b>=1&&b-1<nb){slot_t*s=&S[(b-1)&3];const double*d=disc+s->o,*q=qty+s->o;for(long x=0;x<s->c;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmple_epu64_mask(_mm512_sub_epi64(hib,_mm512_load_si512(d+s->R[x])),rng));
   long c=s->c=pack6(s->R,s->M,T,0,s->c,0,1);for(long a=0;a<c;a++)PFX(q+s->R[a],H2);}
  if(b>=2&&b-2<nb){slot_t*s=&S[(b-2)&3];const double*p=price+s->o,*q=qty+s->o;for(long x=0;x<s->c;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmp_pd_mask(q24,_mm512_load_pd(q+s->R[x]),_CMP_GT_OQ));
   long c=s->c=pack6(s->R,s->M,T,0,s->c,0,1);for(long a=0;a<c;a++)PFX(p+s->R[a],H3);}
  if(b>=3&&b-3<nb){slot_t*s=&S[(b-3)&3];const double*p=price+s->o,*d=disc+s->o;for(long a=0;a<s->c;a++){long j=s->R[a];__mmask8 m=s->M[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(p+j)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(d+j)));k+=_mm_popcnt_u32(m);}}
 }
 for(;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}
 return k;}
#define P6(N,B,a,b,c) static long N(A){return pipe6(price,disc,qty,ok,n,px,pd,B,a,b,c);}
P6(q_1k,1024,1,1,1) P6(q_2k,2048,1,1,1) P6(q_4k,4096,1,1,1) P6(q_8k,8192,1,1,1) P6(q_16k,16384,1,1,1) P6(q_8k_T1,8192,2,2,2) P6(q_4k_T1,4096,2,2,2)
static inline __attribute__((always_inline)) long gen7(A,int H1,int H2,int H3,long CK,long PD){
 uint16_t*R=R6;uint8_t*M=M6,*T=T6;long e=n&~63L,i=e,k=0,g=e/8;
 for(long b=0;b<e;b+=64){if(PD)_mm_prefetch((const char*)(ok+b+PD),_MM_HINT_T0);__m512i v=_mm512_load_si512(ok+b);_store_mask64((__mmask64*)(T+b/8),_mm512_test_epi8_mask(v,v));}
 long c=0;{__m512i r0=_mm512_load_si512(IOTA),r1=_mm512_add_epi16(r0,_mm512_set1_epi16(256)),st=_mm512_set1_epi16(512);
  for(long a=0;a<g;a+=64){__m512i t=_mm512_load_si512(T+a);uint64_t v=g-a>=64?~0ull:_bzhi_u64(~0ull,g-a);uint64_t nz=_mm512_mask_test_epi8_mask(v,t,t);uint32_t n0=nz,n1=nz>>32;long c1=c+_mm_popcnt_u32(n0);
   _mm512_storeu_si512(R+c,_mm512_maskz_compress_epi16(n0,r0));_mm512_storeu_si512(R+c1,_mm512_maskz_compress_epi16(n1,r1));_mm512_storeu_si512(M+c,_mm512_maskz_compress_epi8(nz,t));c=c1+_mm_popcnt_u32(n1);
   r0=_mm512_add_epi16(r0,st);r1=_mm512_add_epi16(r1,st);}}
 for(long a=0;a<c;a++)PFX(disc+R[a],H1);
 const __m512i hib=_mm512_castpd_si512(_mm512_set1_pd(0.07)),rng=_mm512_sub_epi64(hib,_mm512_castpd_si512(_mm512_set1_pd(0.05)));const __m512d q24=_mm512_set1_pd(24.0);
 long cn=c,pf=0;c=0;
 for(long a=0;a<cn;a+=CK){long ae=a+CK<cn?a+CK:cn;
  for(long x=a;x<ae;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmple_epu64_mask(_mm512_sub_epi64(hib,_mm512_load_si512(disc+R[x])),rng));
  c=pack6(R,M,T,a,ae,c,1);for(;pf<c;pf++)PFX(qty+R[pf],H2);}
 cn=c;c=0;pf=0;
 for(long a=0;a<cn;a+=CK){long ae=a+CK<cn?a+CK:cn;
  for(long x=a;x<ae;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmp_pd_mask(q24,_mm512_load_pd(qty+R[x]),_CMP_GT_OQ));
  c=pack6(R,M,T,a,ae,c,1);for(;pf<c;pf++)PFX(price+R[pf],H3);}
 for(long a=0;a<c;a++){long j=R[a];__mmask8 m=M[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(price+j)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(disc+j)));k+=_mm_popcnt_u32(m);}
 for(;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}
 return k;}

#define G7(N,PD) static long N(A){return gen7(price,disc,qty,ok,n,px,pd,1,1,1,65536,PD);}
G7(g7_d1k,1024) G7(g7_d4k,4096) G7(g7_d8k,8192) G7(g7_d16k,16384)

// ---- 第7世代: 主要ループをインラインアセンブラで書き、8組ずつ展開
static inline __attribute__((always_inline)) void a_date(const uint8_t*ok,uint8_t*T,long rows){const uint8_t*p=ok,*e=ok+rows;
 __asm__ volatile("1:\n vmovdqa64 (%[p]),%%zmm16\n vmovdqa64 64(%[p]),%%zmm17\n vmovdqa64 128(%[p]),%%zmm18\n vmovdqa64 192(%[p]),%%zmm19\n"
 " vptestmb %%zmm16,%%zmm16,%%k1\n vptestmb %%zmm17,%%zmm17,%%k2\n vptestmb %%zmm18,%%zmm18,%%k3\n vptestmb %%zmm19,%%zmm19,%%k4\n"
 " kmovq %%k1,(%[t])\n kmovq %%k2,8(%[t])\n kmovq %%k3,16(%[t])\n kmovq %%k4,24(%[t])\n add $256,%[p]\n add $32,%[t]\n cmp %[e],%[p]\n jb 1b\n"
 :[p]"+r"(p),[t]"+r"(T):[e]"r"(e):"zmm16","zmm17","zmm18","zmm19","k1","k2","k3","k4","memory","cc");}
static inline __attribute__((always_inline)) void a_pf(const double*base,const uint16_t*R,long c){if(!c)return;const uint16_t*e=R+c;unsigned long x;
 __asm__ volatile("1:\n .irp o,0,2,4,6,8,10,12,14\n movzwl \\o(%[r]),%k[x]\n prefetcht0 (%[b],%[x],8)\n .endr\n add $16,%[r]\n cmp %[e],%[r]\n jb 1b\n":[r]"+r"(R),[x]"=&r"(x):[b]"r"(base),[e]"r"(e):"cc");}
static inline __attribute__((always_inline)) void a_disc(const double*base,const uint16_t*R,uint8_t*T,long c,__m512i hib,__m512i rng){if(!c)return;const uint16_t*e=R+c;unsigned long x;
 __asm__ volatile("1:\n .irp o,0,1,2,3,4,5,6,7\n movzwl 2*\\o(%[r]),%k[x]\n vpsubq (%[b],%[x],8),%[h],%%zmm16\n vpcmpleuq %[g],%%zmm16,%%k1\n kmovb %%k1,\\o(%[t])\n .endr\n add $16,%[r]\n add $8,%[t]\n cmp %[e],%[r]\n jb 1b\n"
 :[r]"+r"(R),[t]"+r"(T),[x]"=&r"(x):[b]"r"(base),[e]"r"(e),[h]"v"(hib),[g]"v"(rng):"zmm16","k1","memory","cc");}
static inline __attribute__((always_inline)) void a_qty(const double*base,const uint16_t*R,uint8_t*T,long c,__m512d q24){if(!c)return;const uint16_t*e=R+c;unsigned long x;
 __asm__ volatile("1:\n .irp o,0,1,2,3,4,5,6,7\n movzwl 2*\\o(%[r]),%k[x]\n vcmpgt_oqpd (%[b],%[x],8),%[h],%%k1\n kmovb %%k1,\\o(%[t])\n .endr\n add $16,%[r]\n add $8,%[t]\n cmp %[e],%[r]\n jb 1b\n"
 :[r]"+r"(R),[t]"+r"(T),[x]"=&r"(x):[b]"r"(base),[e]"r"(e),[h]"v"(q24):"k1","memory","cc");}
#define PAD(R,c) _mm_storeu_si128((void*)((R)+(c)),_mm_set1_epi16((R)[0]))
static inline __attribute__((always_inline)) long gen8(A,int grp){uint16_t*R=R6;uint8_t*M=M6,*T=T6;long e=n&~255L,i=e,k=0,g=e/8,c=0;if(e){
 const __m512i hib=_mm512_castpd_si512(_mm512_set1_pd(0.07)),rng=_mm512_sub_epi64(hib,_mm512_castpd_si512(_mm512_set1_pd(0.05))),st=_mm512_set1_epi16(512);const __m512d q24=_mm512_set1_pd(24.0);
 a_date(ok,T,e);{__m512i r0=_mm512_load_si512(IOTA),r1=_mm512_add_epi16(r0,_mm512_set1_epi16(256));
  for(long a=0;a<g;a+=64){__m512i t=_mm512_load_si512(T+a);uint64_t v=g-a>=64?~0ull:_bzhi_u64(~0ull,g-a);uint64_t nz=_mm512_mask_test_epi8_mask(v,t,t);uint32_t n0=nz,n1=nz>>32;long c1=c+_mm_popcnt_u32(n0);
   _mm512_storeu_si512(R+c,_mm512_maskz_compress_epi16(n0,r0));_mm512_storeu_si512(R+c1,_mm512_maskz_compress_epi16(n1,r1));_mm512_storeu_si512(M+c,_mm512_maskz_compress_epi8(nz,t));c=c1+_mm_popcnt_u32(n1);
   r0=_mm512_add_epi16(r0,st);r1=_mm512_add_epi16(r1,st);}}
 PAD(R,c);a_pf(disc,R,c);a_disc(disc,R,T,c,hib,rng);c=pack6(R,M,T,0,c,0,1);
 PAD(R,c);a_pf(qty,R,c);a_qty(qty,R,T,c,q24);c=pack6(R,M,T,0,c,0,1);
 PAD(R,c);a_pf(price,R,c);
 if(grp){for(long a=0;a<c;a++){long j=R[a];__mmask8 m=M[a];_mm512_storeu_pd(px+k,_mm512_maskz_loadu_pd(m,price+j));_mm512_storeu_pd(pd+k,_mm512_load_pd(disc+j));k+=8;}}
 else for(long a=0;a<c;a++){long j=R[a];__mmask8 m=M[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(price+j)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(disc+j)));k+=_mm_popcnt_u32(m);}}
 for(;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}
 return k;}
#define PFL(col) do{if(o&2)a_pf(col,R,c);else if(o&8){for(long x=0;x<c;x++){PFX(col+R[x],1);_mm_pause();}}else if(o&16){for(long x=0;x<c;x++){__asm__ volatile("nop;nop;nop;nop;nop;nop;nop;nop;nop;nop;nop;nop");PFX(col+R[x],1);}}else if(o&32){for(long x=c;x-->0;)PFX(col+R[x],1);}else for(long x=0;x<c;x++)PFX(col+R[x],1);}while(0)
static inline __attribute__((always_inline)) long gen9(A,int o){uint16_t*R=R6;uint8_t*M=M6,*T=T6;long e=n&~255L,i=e,k=0,g=e/8,c=0;if(e){
 const __m512i hib=_mm512_castpd_si512(_mm512_set1_pd(0.07)),rng=_mm512_sub_epi64(hib,_mm512_castpd_si512(_mm512_set1_pd(0.05))),st=_mm512_set1_epi16(512);const __m512d q24=_mm512_set1_pd(24.0);
 if(o&1)a_date(ok,T,e);else for(long b=0;b<e;b+=64){__m512i v=_mm512_load_si512(ok+b);_store_mask64((__mmask64*)(T+b/8),_mm512_test_epi8_mask(v,v));}{__m512i r0=_mm512_load_si512(IOTA),r1=_mm512_add_epi16(r0,_mm512_set1_epi16(256));
  for(long a=0;a<g;a+=64){__m512i t=_mm512_load_si512(T+a);uint64_t v=g-a>=64?~0ull:_bzhi_u64(~0ull,g-a);uint64_t nz=_mm512_mask_test_epi8_mask(v,t,t);uint32_t n0=nz,n1=nz>>32;long c1=c+_mm_popcnt_u32(n0);
   _mm512_storeu_si512(R+c,_mm512_maskz_compress_epi16(n0,r0));_mm512_storeu_si512(R+c1,_mm512_maskz_compress_epi16(n1,r1));_mm512_storeu_si512(M+c,_mm512_maskz_compress_epi8(nz,t));c=c1+_mm_popcnt_u32(n1);
   r0=_mm512_add_epi16(r0,st);r1=_mm512_add_epi16(r1,st);}}
 PAD(R,c);PFL(disc);if(o&4)a_disc(disc,R,T,c,hib,rng);else for(long x=0;x<c;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmple_epu64_mask(_mm512_sub_epi64(hib,_mm512_load_si512(disc+R[x])),rng));c=pack6(R,M,T,0,c,0,1);
 PAD(R,c);PFL(qty);if(o&4)a_qty(qty,R,T,c,q24);else for(long x=0;x<c;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmp_pd_mask(q24,_mm512_load_pd(qty+R[x]),_CMP_GT_OQ));c=pack6(R,M,T,0,c,0,1);
 PAD(R,c);PFL(price);
 if(0){for(long a=0;a<c;a++){long j=R[a];__mmask8 m=M[a];_mm512_storeu_pd(px+k,_mm512_maskz_loadu_pd(m,price+j));_mm512_storeu_pd(pd+k,_mm512_load_pd(disc+j));k+=8;}}
 else for(long a=0;a<c;a++){long j=R[a];__mmask8 m=M[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(price+j)));_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(disc+j)));k+=_mm_popcnt_u32(m);}}
 for(;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}
 return k;}
static long g9_0(A){return gen9(price,disc,qty,ok,n,px,pd,0);}
static long g9_1(A){return gen9(price,disc,qty,ok,n,px,pd,1);}
static long g9_2(A){return gen9(price,disc,qty,ok,n,px,pd,2);}
static long g9_4(A){return gen9(price,disc,qty,ok,n,px,pd,4);}
static long g9_5(A){return gen9(price,disc,qty,ok,n,px,pd,5);}
static long g9_7(A){return gen9(price,disc,qty,ok,n,px,pd,7);}
static long g9_8(A){return gen9(price,disc,qty,ok,n,px,pd,8);}
static long g9_16(A){return gen9(price,disc,qty,ok,n,px,pd,16);}
static long g9_32(A){return gen9(price,disc,qty,ok,n,px,pd,32);}
static long g8(A){return gen8(price,disc,qty,ok,n,px,pd,0);}
static long g8_group(A){return gen8(price,disc,qty,ok,n,px,pd,1);}
G6(g6_211L,2,1,1,65536) G6(g6_311L,3,1,1,65536) G6(g6_222L,2,2,2,65536) G6(g6_333L,3,3,3,65536) G6(g6_331L,3,3,1,65536)

// ---- 第8世代: 段1-3は小ブロック(8K行)ごと、priceは大ブロック(呼び出し単位)分の候補をためてからまとめて取りに行く
static inline __attribute__((always_inline)) long gen10(A,int H1,int H2,int H3,long BK){static __thread uint32_t PR[262144/8+64];static __thread uint8_t PM[262144/8+64];uint16_t*R=R6;uint8_t*M=M6,*T=T6;long N=n&~63L,k=0,np=0;
 const __m512i hib=_mm512_castpd_si512(_mm512_set1_pd(0.07)),rng=_mm512_sub_epi64(hib,_mm512_castpd_si512(_mm512_set1_pd(0.05)));const __m512d q24=_mm512_set1_pd(24.0);
 for(long o=0;o<N;o+=BK){long e=N-o<BK?N-o:BK,g=e/8,c=0;const double*d=disc+o,*q=qty+o;
  for(long b=0;b<e;b+=64){__m512i v=_mm512_load_si512(ok+o+b);_store_mask64((__mmask64*)(T+b/8),_mm512_test_epi8_mask(v,v));}
  {__m512i r0=_mm512_load_si512(IOTA),r1=_mm512_add_epi16(r0,_mm512_set1_epi16(256)),st=_mm512_set1_epi16(512);
  for(long a=0;a<g;a+=64){__m512i t=_mm512_load_si512(T+a);uint64_t v=g-a>=64?~0ull:_bzhi_u64(~0ull,g-a);uint64_t nz=_mm512_mask_test_epi8_mask(v,t,t);uint32_t n0=nz,n1=nz>>32;long c1=c+_mm_popcnt_u32(n0);
   _mm512_storeu_si512(R+c,_mm512_maskz_compress_epi16(n0,r0));_mm512_storeu_si512(R+c1,_mm512_maskz_compress_epi16(n1,r1));_mm512_storeu_si512(M+c,_mm512_maskz_compress_epi8(nz,t));c=c1+_mm_popcnt_u32(n1);r0=_mm512_add_epi16(r0,st);r1=_mm512_add_epi16(r1,st);}}
  for(long a=0;a<c;a++)PFX(d+R[a],H1);
  for(long x=0;x<c;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmple_epu64_mask(_mm512_sub_epi64(hib,_mm512_load_si512(d+R[x])),rng));c=pack6(R,M,T,0,c,0,1);
  for(long a=0;a<c;a++)PFX(q+R[a],H2);
  for(long x=0;x<c;x++)_store_mask8((__mmask8*)(T+x),_mm512_cmp_pd_mask(q24,_mm512_load_pd(q+R[x]),_CMP_GT_OQ));c=pack6(R,M,T,0,c,0,1);
  for(long a=0;a<c;a++){long j=R[a];__mmask8 m=M[a];_mm512_storeu_pd(pd+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(d+j)));k+=_mm_popcnt_u32(m);PR[np]=o+j;PM[np++]=m;}}
 for(long a=0;a<np;a++)PFX(price+PR[a],H3);
 k=0;for(long a=0;a<np;a++){__mmask8 m=PM[a];_mm512_storeu_pd(px+k,_mm512_maskz_compress_pd(m,_mm512_load_pd(price+PR[a])));k+=_mm_popcnt_u32(m);}
 for(long i=N;i<n;i++)if(ok[i]&&disc[i]>=0.05&&disc[i]<=0.07&&qty[i]<24.0){px[k]=price[i];pd[k]=disc[i];k++;}
 return k;}
#define G10(N,a,b,c) static long N(A){return gen10(price,disc,qty,ok,n,px,pd,a,b,c,8192);}
G10(g10_111,1,1,1) G10(g10_112,1,1,2) G10(g10_122,1,2,2) G10(g10_113,1,1,3)
G6(g6_112L,1,1,2,65536) G6(g6_121L,1,2,1,65536) G6(g6_122L,1,2,2,65536)
#define VX(f) {#f "_32k",f,32768},{#f "_64k",f,65536},{#f "_128k",f,131072}
#define VV(f) {#f "_4k",f,4096},{#f "_8k",f,8192},{#f "_16k",f,16384}
static long bw_all(A){__m512d s=_mm512_setzero_pd();for(long i=0;i<n;i+=4096){long m=n-i<4096?n-i:4096;s=_mm512_add_pd(s,rd(price+i,m));s=_mm512_add_pd(s,rd(disc+i,m));s=_mm512_add_pd(s,rd(qty+i,m));s=_mm512_add_pd(s,rd((double*)(ok+i),m/8));}px[0]=_mm512_reduce_add_pd(s);return -(1L<<40);}
static long bw_3col(A){__m512d s=rd(price,n);px[0]=_mm512_reduce_add_pd(s);s=rd(disc,n);px[0]+=_mm512_reduce_add_pd(s);px[0]+=_mm512_reduce_add_pd(rd(qty,n));return -(1L<<40);}
static long bw_date(A){px[0]=_mm512_reduce_add_pd(rd((double*)ok,n/8));return -(1L<<40);}
static long bw_disc(A){px[0]=_mm512_reduce_add_pd(rd(disc,n));return -(1L<<40);}
const kern_t kernels[]={
{"scalar_branch",scalar_branch,0},{"scalar_nobranch",scalar_nobranch,0},
{"simd_all",simd_all,0},{"simd_all_b4k",simd_all,4096},{"simd_skip",simd_skip,0},{"simd_skip_b4k",simd_skip,4096},{"simd_skip1_b4k",simd_skip1,4096},
{"staged_t0_1k",staged_t0,1024},{"staged_t0_4k",staged_t0,4096},{"staged_t0_16k",staged_t0,16384},{"staged_t0_64k",staged_t0,65536},{"staged_nta_1k",staged_nta,1024},{"staged_nta_4k",staged_nta,4096},

#define V(f) {#f "_2k",f,2048},{#f "_8k",f,8192},{#f "_32k",f,32768}
V(g2_000),V(g2_111),V(g2_222),V(g2_333),V(g2_1bb),V(g2_2bb),V(g2_011),V(g2_022),V(g3_111),V(g3_222),V(g3_333),V(g3_011),
V(g4_111),V(g4_222),V(g4_333),V(g4_211),
#define P(f) {#f,f,65536}
P(p1_512),P(p1_1k),P(p1_2k),P(p1_4k),P(p2_1k),P(p2_2k),P(p2_4k),P(p2_8k),P(p3_4k),P(p3_8k),
V(g4_233),V(g4_133),V(g3_133),V(g3_233),{"g4_333_128k",g4_333,131072},{"g4_133_64k",g4_133,65536},{"g4_333_64k",g4_333,65536},{"p3_16k",p3_16k,131072},{"p3_8kL",p3_8k,262144},
V(g5_111),V(g5_133),V(g5_333),
V(g6_111),V(g6_133),V(g6_333),V(g6_111L),V(g6_111s),V(g6_133L),
{"g7_d1k",g7_d1k,8192},{"g7_d4k",g7_d4k,8192},{"g7_d8k",g7_d8k,8192},{"g7_d16k",g7_d16k,8192},{"g7_d8k_16k",g7_d8k,16384},{"g9_0",g9_0,8192},{"g9_1",g9_1,8192},{"g9_2",g9_2,8192},{"g9_4",g9_4,8192},{"g9_5",g9_5,8192},{"g9_7",g9_7,8192},{"g9_8",g9_8,8192},{"g9_16",g9_16,8192},{"g9_32",g9_32,8192},{"g8_8k",g8,8192},{"g8_12k",g8,12288},{"g8_16k",g8,16384},{"g8_4k",g8,4096},{"g8_group_8k",g8_group,8192},{"q_1k",q_1k,131072},{"q_2k",q_2k,131072},{"q_4k",q_4k,131072},{"q_8k",q_8k,262144},{"q_16k",q_16k,262144},{"q_8k_T1",q_8k_T1,262144},{"q_4k_T1",q_4k_T1,131072},V(g6_211L),V(g6_311L),V(g6_222L),V(g6_333L),V(g6_331L),VX(g10_111),VX(g10_112),VX(g10_122),VX(g10_113),V(g6_112L),V(g6_121L),V(g6_122L),VV(g6_000L),VV(g6_011L),VV(g6_100L),VV(g6_110L),VV(g6_113L),{"g6_111L_4k",g6_111L,4096},{"g6_111L_16k",g6_111L,16384},{"floor_T0",floor_T0,8192},{"floor_T1",floor_T1,8192},{"floor_no",floor_no,8192},
{"bw_all",bw_all,0},{"bw_3col",bw_3col,0},{"bw_date",bw_date,0},{"bw_disc",bw_disc,0},{0}};
