/*
 * lineitem_file.h - 生成ツールとQ6プログラムが共有するファイル形式
 *
 * 1ファイルに、Q6で使う4列だけを列ごとに連続して格納する(列指向のバイナリ)。
 *
 *   [ヘッダ 4096バイト]
 *   [l_extendedprice : double  x n]   単位はドル
 *   [l_discount      : double  x n]   0.00, 0.01, ..., 0.10
 *   [l_quantity      : double  x n]   1.0 .. 50.0
 *   [l_shipdate      : int32_t x n]   1970-01-01からの日数
 *
 * 各列の先頭は4096バイト境界に揃える。メモリ上の配列と同じ並びなので、
 * 変換なしで配列へ直接readできる。
 */
#ifndef LINEITEM_FILE_H
#define LINEITEM_FILE_H

#include <stdint.h>

#define LI_MAGIC        "TPCHQ6LI"
#define LI_VERSION      1u
#define LI_ENDIAN_TAG   0x01020304u
#define LI_ALIGN        4096u

enum { LI_COL_PRICE, LI_COL_DISCOUNT, LI_COL_QUANTITY, LI_COL_SHIPDATE, LI_NCOLS };

typedef struct {
    char     magic[8];
    uint32_t version;
    uint32_t endian_tag;            /* 書いた機械と読む機械のバイト順の確認用 */
    int64_t  nrows;
    int64_t  sf_milli;              /* スケールファクタ x 1000 */
    int64_t  col_offset[LI_NCOLS];  /* 各列のファイル先頭からの位置 */
    /* 検算用: 生成時に整数演算で求めたQ6の厳密な答え */
    int64_t  q6_rows;               /* 条件に合う行数 */
    int64_t  q6_revenue_e4;         /* revenue x 10000 */
} li_header_t;

/* 1970-01-01からの日数で表した日付 */
#define DAY_1992_01_01  8035
#define DAY_1994_01_01  8766
#define DAY_1995_01_01  9131

static inline int64_t li_align_up(int64_t x)
{
    return (x + LI_ALIGN - 1) / LI_ALIGN * LI_ALIGN;
}

#endif
