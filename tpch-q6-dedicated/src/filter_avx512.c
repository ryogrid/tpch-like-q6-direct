/*
 * filter_avx512.c - AVX-512による絞り込み
 *
 * 考え方: 8行(doubleで64バイト = 1キャッシュライン)を1組として扱い、
 * 条件を1つ調べるたびに、残った組だけの一覧を作る。次の列は残った組のラインしか読まない。
 *
 *   段1  date_ok を64行ずつ調べる                -> 残る組 約40%
 *   段2  残った組の discount だけを読んで調べる   -> 残る組 約22%
 *   段3  残った組の quantity だけを読んで調べる   -> 残る組 約13%
 *   段4  残った組の price だけを読み、合った行を詰める
 *
 * 段2から4の前に、これから読むラインをまとめてprefetcht0で取りに行かせる。
 * 各段のループには、行ごとの条件分岐がない。
 */
#include <immintrin.h>
#include <stdint.h>

#include "filter.h"

#if !defined(__AVX512F__) || !defined(__AVX512BW__) || !defined(__AVX512DQ__) || \
    !defined(__AVX512VBMI2__) || !defined(__BMI2__) || !defined(__POPCNT__)
#error "This version needs AVX-512 F/BW/DQ/VBMI2 and BMI2. Build on such a CPU, or set ARCH in the Makefile."
#endif

#define GROUPS (FILTER_BLOCK / 8)       /* 1ブロックの組の数 */
#define SLACK  64                       /* 64要素単位の読み書きがはみ出す分 */

/* 組の番号の代わりに、組の先頭の行番号(0, 8, 16, ...)を持つ。そのまま番地の計算に使える */
static const uint16_t first_rows[32] __attribute__((aligned(64))) = {
    0, 8, 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120,
    128, 136, 144, 152, 160, 168, 176, 184, 192, 200, 208, 216, 224, 232, 240, 248
};

/* 残り件数がrestのとき、64個のうち有効な分だけ1にしたマスク */
static inline uint64_t valid_mask(long rest)
{
    return rest >= 64 ? ~0ULL : _bzhi_u64(~0ULL, (unsigned)rest);
}

/* 64組分の行番号(r0, r1)とマスク(m)のうち、keepが1のものをrows[k..]とmasks[k..]へ詰める */
static inline long append(uint16_t *rows, uint8_t *masks, long k, uint64_t keep,
                          __m512i r0, __m512i r1, __m512i m)
{
    uint32_t k0 = (uint32_t)keep, k1 = (uint32_t)(keep >> 32);
    long mid = k + _mm_popcnt_u32(k0);
    _mm512_storeu_si512(rows + k,   _mm512_maskz_compress_epi16(k0, r0));
    _mm512_storeu_si512(rows + mid, _mm512_maskz_compress_epi16(k1, r1));
    _mm512_storeu_si512(masks + k,  _mm512_maskz_compress_epi8(keep, m));
    return mid + _mm_popcnt_u32(k1);
}

/* 新しい判定結果hitを今のマスクに重ね、まだ合う行が残っている組だけを前に詰める。
 * 書き込む位置は読み込む位置を追い越さないので、同じ配列の中で詰められる */
static inline long narrow(uint16_t *rows, uint8_t *masks, const uint8_t *hit, long count)
{
    long k = 0;
    for (long a = 0; a < count; a += 64) {
        __m512i m = _mm512_and_si512(_mm512_load_si512(masks + a), _mm512_load_si512(hit + a));
        uint64_t keep = _mm512_mask_test_epi8_mask(valid_mask(count - a), m, m);
        k = append(rows, masks, k, keep,
                   _mm512_load_si512(rows + a), _mm512_load_si512(rows + a + 32), m);
    }
    return k;
}

/* このループは展開しない。1つのprefetch命令が昇順に進むほうが速かった(8つに展開すると約10%遅い) */
static inline void prefetch_groups(const double *column, const uint16_t *rows, long count)
{
    for (long a = 0; a < count; a++)
        _mm_prefetch((const char *)(column + rows[a]), _MM_HINT_T0);
}

long filter_avx512(const double *price, const double *discount, const double *quantity,
                   const unsigned char *date_ok, long n, double *out_price, double *out_discount)
{
    uint16_t rows[GROUPS + SLACK] __attribute__((aligned(64)));     /* 残っている組 */
    uint8_t masks[GROUPS + SLACK] __attribute__((aligned(64)));     /* 組の中でまだ合う行 */
    uint8_t hit[GROUPS + SLACK] __attribute__((aligned(64)));       /* 今の段の判定結果 */
    const long simd_rows = n & ~63L;
    const long groups = simd_rows / 8;
    long k = 0;

    /* 段1: date_okが0でない行を64行ずつビットにし、1行でも残った組の一覧を作る */
    for (long i = 0; i < simd_rows; i += 64) {
        __m512i v = _mm512_load_si512(date_ok + i);
        _store_mask64((__mmask64 *)(hit + i / 8), _mm512_test_epi8_mask(v, v));
    }
    long count = 0;
    __m512i r0 = _mm512_load_si512(first_rows);
    __m512i r1 = _mm512_add_epi16(r0, _mm512_set1_epi16(256));
    const __m512i step = _mm512_set1_epi16(512);
    for (long a = 0; a < groups; a += 64) {
        __m512i m = _mm512_load_si512(hit + a);
        uint64_t keep = _mm512_mask_test_epi8_mask(valid_mask(groups - a), m, m);
        count = append(rows, masks, count, keep, r0, r1, m);
        r0 = _mm512_add_epi16(r0, step);
        r1 = _mm512_add_epi16(r1, step);
    }

    /* 段2: 0.05 <= discount <= 0.07
     * 正のdoubleは、ビット列を整数とみなしても大小が変わらない。そこで
     * (0.07のビット列 - x) を符号なしで比べ、2回の比較を引き算と比較1回にする。
     * 負の数、NaN、無限大は差が大きな値になるので、元の条件と同じく外れる */
    const __m512i high = _mm512_castpd_si512(_mm512_set1_pd(0.07));
    const __m512i width = _mm512_sub_epi64(high, _mm512_castpd_si512(_mm512_set1_pd(0.05)));
    prefetch_groups(discount, rows, count);
    for (long a = 0; a < count; a++) {
        __m512i x = _mm512_load_si512(discount + rows[a]);
        _store_mask8((__mmask8 *)(hit + a),
                     _mm512_cmple_epu64_mask(_mm512_sub_epi64(high, x), width));
    }
    count = narrow(rows, masks, hit, count);

    /* 段3: quantity < 24 */
    const __m512d limit = _mm512_set1_pd(24.0);
    prefetch_groups(quantity, rows, count);
    for (long a = 0; a < count; a++)
        _store_mask8((__mmask8 *)(hit + a),
                     _mm512_cmp_pd_mask(limit, _mm512_load_pd(quantity + rows[a]), _CMP_GT_OQ));
    count = narrow(rows, masks, hit, count);

    /* 段4: 合った行だけを詰めて書く。discountは段2で読んだものがキャッシュに残っている */
    prefetch_groups(price, rows, count);
    for (long a = 0; a < count; a++) {
        __mmask8 m = masks[a];
        _mm512_storeu_pd(out_price + k,
                         _mm512_maskz_compress_pd(m, _mm512_load_pd(price + rows[a])));
        _mm512_storeu_pd(out_discount + k,
                         _mm512_maskz_compress_pd(m, _mm512_load_pd(discount + rows[a])));
        k += _mm_popcnt_u32(m);
    }

    /* 64行に満たない端数 */
    return k + filter_scalar(price + simd_rows, discount + simd_rows, quantity + simd_rows,
                             date_ok + simd_rows, n - simd_rows, out_price + k, out_discount + k);
}
