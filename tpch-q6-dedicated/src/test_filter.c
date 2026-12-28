/*
 * test_filter - AVX-512版と1行ずつの版が、同じ行を同じ順に選ぶことを確かめる
 *
 *   test_filter          境界値と乱数のデータ、あらゆる端数
 *   test_filter FILE     データファイルの全ブロック
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench_common.h"
#include "filter.h"

static double ax[FILTER_BLOCK + FILTER_SLACK], ay[FILTER_BLOCK + FILTER_SLACK];
static double bx[FILTER_BLOCK + FILTER_SLACK], by[FILTER_BLOCK + FILTER_SLACK];

static long compare(const double *p, const double *d, const double *q,
                    const unsigned char *ok, long n, const char *what)
{
    long a = filter_avx512(p, d, q, ok, n, ax, ay);
    long b = filter_scalar(p, d, q, ok, n, bx, by);
    if (a != b || memcmp(ax, bx, (size_t)b * 8) != 0 || memcmp(ay, by, (size_t)b * 8) != 0) {
        printf("MISMATCH: %s, n=%ld, avx512=%ld rows, scalar=%ld rows\n", what, n, a, b);
        exit(1);
    }
    return b;
}

static uint64_t state = 1;
static uint64_t rnd(void)
{
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    return state >> 33;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        lineitem_t li;
        lineitem_load(argv[1], &li);
        long rows = 0;
        for (long i = 0; i < li.n; i += FILTER_BLOCK)
            rows += compare(li.price + i, li.discount + i, li.quantity + i, li.date_ok + i,
                            li.n - i < FILTER_BLOCK ? li.n - i : FILTER_BLOCK, argv[1]);
        printf("%s: all %ld selected rows identical%s\n", argv[1], rows,
               rows == li.hdr.q6_rows ? "" : " but the count differs from the generator");
        int bad = rows != li.hdr.q6_rows;
        lineitem_free(&li);
        return bad;
    }

    double *p = alloc_aligned(FILTER_BLOCK * 8), *d = alloc_aligned(FILTER_BLOCK * 8);
    double *q = alloc_aligned(FILTER_BLOCK * 8);
    unsigned char *ok = alloc_aligned(FILTER_BLOCK);
    const double ds[] = { 0.05, 0.06, 0.07, nextafter(0.05, 0), nextafter(0.05, 1),
                          nextafter(0.07, 0), nextafter(0.07, 1), 0.04, 0.08, 0.0, -0.0,
                          -0.06, NAN, -NAN, INFINITY, -INFINITY, 5e-324, 1.0 };
    const double qs[] = { 1, 23, 24, 25, 50, nextafter(24, 0), nextafter(24, 25), -1,
                          NAN, INFINITY, -INFINITY, -0.0 };
    const unsigned char oks[] = { 1, 2, 128, 255 };
    long tests = 0, rows = 0;

    /* density: 条件に合いやすい値を選ぶ確率(%)。0なら全部外れ、100なら全部合う */
    for (int density = 0; density <= 100; density += 10)
        for (int rep = 0; rep < 3; rep++) {
            for (long i = 0; i < FILTER_BLOCK; i++) {
                int good = (long)(rnd() % 100) < density;
                p[i] = (double)(rnd() % 10000000) / 100.0 + 1.0;
                d[i] = good ? ds[rnd() % 3] : ds[rnd() % (sizeof ds / sizeof ds[0])];
                q[i] = good ? (double)(rnd() % 23 + 1) : qs[rnd() % (sizeof qs / sizeof qs[0])];
                ok[i] = (good || rnd() % 2) ? oks[rnd() % 4] : 0;
            }
            for (long n = 0; n <= FILTER_BLOCK; n += n < 1100 ? 1 : 61, tests++)
                rows += compare(p, d, q, ok, n, "random data");
            rows += compare(p, d, q, ok, FILTER_BLOCK, "random data");
            tests++;
        }
    printf("random data: %ld tests, %ld selected rows identical\n", tests, rows);
    return 0;
}
