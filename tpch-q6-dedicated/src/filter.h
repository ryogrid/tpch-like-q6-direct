/* filter.h - Q6の絞り込み。条件に合う行のpriceとdiscountを、元の順のまま詰める */
#ifndef FILTER_H
#define FILTER_H

/* 1回の呼び出しで処理する行数の上限。64の倍数 */
#define FILTER_BLOCK 8192

/* 出力の配列は、詰めた結果より8要素ぶん後ろまで書き込むことがある */
#define FILTER_SLACK 8

/*
 * AVX-512版。price, discount, quantity, date_okは64バイト境界に揃っていること。
 * n は0以上FILTER_BLOCK以下。端数は1行ずつ処理する。戻り値は条件に合った行数
 */
long filter_avx512(const double *price, const double *discount, const double *quantity,
                   const unsigned char *date_ok, long n, double *out_price, double *out_discount);

/* 元のDDOT版と同じ、1行ずつの判定。検算と比較に使う */
long filter_scalar(const double *price, const double *discount, const double *quantity,
                   const unsigned char *date_ok, long n, double *out_price, double *out_discount);

#endif
