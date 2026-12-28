/* bench_common.h - データの読み込み、時間計測、統計(Q6プログラムの共通部分) */
#ifndef BENCH_COMMON_H
#define BENCH_COMMON_H

#include <stdint.h>
#include <time.h>

#include "lineitem_file.h"

typedef struct {
    li_header_t    hdr;
    long           n;
    double        *price;       /* l_extendedprice */
    double        *discount;    /* l_discount */
    double        *quantity;    /* l_quantity */
    unsigned char *date_ok;     /* 1994-01-01 <= l_shipdate < 1995-01-01 なら1 */
} lineitem_t;

/* ファイルの全列をメモリへ読み込み、l_shipdateからdate_okを作る。失敗したら終了する */
void lineitem_load(const char *path, lineitem_t *li);
void lineitem_free(lineitem_t *li);

/* 64バイト境界に揃えたメモリ。失敗したら終了する */
void *alloc_aligned(int64_t bytes);

/* 大きな配列で2MBのページを使うか(既定は1) */
void set_huge_pages(int on);

static inline double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* 平均、中央値、最小、最大をミリ秒で1行に出力する */
void print_stats(const char *label, const double *sec, int n);

/* 生成時に求めた厳密な答えと比べて結果を出力する。合えば0、違えば1を返す */
int check_result(const lineitem_t *li, double revenue);

/* 整数のオプション引数を読む。範囲外なら終了する */
int parse_int(const char *name, const char *text, int lo, int hi);

#endif
