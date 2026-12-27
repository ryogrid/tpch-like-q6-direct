/*
 * q6_ddot - TPC-H Q6の内積の部分をBLASのDDOTで計算し、平均時間と中央値を出力する
 *
 *   q6_ddot [-m pack|mask] [-r RUNS] [-w WARMUP] [-t THREADS] [-b BLAS_THREADS] [-v] FILE
 *
 * DDOTは条件で行を選べないので、計算を2段階に分ける。
 *
 *   pack: 条件に合う行のpriceとdiscountを詰めた配列を作り、その配列どうしの内積をとる
 *   mask: 条件に合わない行のpriceを0にした配列を作り、全行でdiscountとの内積をとる
 *
 * 1段階目(filter)はOpenMP、2段階目(ddot)はBLASで行い、合計と内訳を計測する。
 */
#include <cblas.h>
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bench_common.h"

/* OpenBLAS固有の関数。ほかのBLASをリンクしたときはNULLになり、呼ばない */
extern void openblas_set_num_threads(int) __attribute__((weak));
extern int openblas_get_num_threads(void) __attribute__((weak));
extern int openblas_get_parallel(void) __attribute__((weak));    /* 0:逐次 1:pthread 2:OpenMP */
extern char *openblas_get_config(void) __attribute__((weak));

/* CBLASの要素数はintなので、それを超える長さは分けて呼ぶ */
#define DDOT_MAX_LEN (1L << 30)

typedef struct {
    double *x;          /* 内積の左側: 詰めたprice、または0で埋めたprice */
    double *y;          /* packのときだけ使う、詰めたdiscount */
    double *tmp_x;      /* packで各スレッドが一時的に書く場所 */
    double *tmp_y;
    long   *count;      /* packで各スレッドが見つけた行数の累計 */
} work_t;

static double ddot(long n, const double *x, const double *y)
{
    double sum = 0.0;
    for (long i = 0; i < n; i += DDOT_MAX_LEN) {
        long m = n - i < DDOT_MAX_LEN ? n - i : DDOT_MAX_LEN;
        sum += cblas_ddot((int)m, x + i, 1, y + i, 1);
    }
    return sum;
}

/* 条件に合う行だけを、元の順のままw->xとw->yの先頭から詰める。行数を返す */
static __attribute__((noinline)) long filter_pack(const lineitem_t *li, work_t *w)
{
    const long n = li->n;
    const double *price = li->price;
    const double *discount = li->discount;
    const double *quantity = li->quantity;
    const unsigned char *date_ok = li->date_ok;
    long total = 0;

#pragma omp parallel
    {
        const int nt = omp_get_num_threads();
        const int id = omp_get_thread_num();
        const long lo = (long)((__int128)n * id / nt);
        const long hi = (long)((__int128)n * (id + 1) / nt);
        double *tx = w->tmp_x + lo;
        double *ty = w->tmp_y + lo;
        long k = 0;

        /* まず自分の範囲の中で詰める */
        for (long i = lo; i < hi; i++) {
            if (date_ok[i] &&
                discount[i] >= 0.05 &&
                discount[i] <= 0.07 &&
                quantity[i] < 24.0) {
                tx[k] = price[i];
                ty[k] = discount[i];
                k++;
            }
        }
        w->count[id + 1] = k;

#pragma omp barrier
#pragma omp single
        {
            w->count[0] = 0;
            for (int t = 0; t < nt; t++)
                w->count[t + 1] += w->count[t];
            total = w->count[nt];
        }
        /* 前のスレッドまでの行数がわかったので、続きの位置へ写す */
        memcpy(w->x + w->count[id], tx, (size_t)k * sizeof *tx);
        memcpy(w->y + w->count[id], ty, (size_t)k * sizeof *ty);
    }
    return total;
}

/* 条件に合わない行のpriceを0にした、全行分の配列をw->xに作る */
static __attribute__((noinline)) void filter_mask(const lineitem_t *li, work_t *w)
{
    const long n = li->n;
    const double *price = li->price;
    const double *discount = li->discount;
    const double *quantity = li->quantity;
    const unsigned char *date_ok = li->date_ok;
    double *x = w->x;

#pragma omp parallel for schedule(static)
    for (long i = 0; i < n; i++) {
        int ok = (date_ok[i] != 0) &
                 (discount[i] >= 0.05) &
                 (discount[i] <= 0.07) &
                 (quantity[i] < 24.0);
        x[i] = ok ? price[i] : 0.0;
    }
}

static void usage(FILE *out)
{
    fprintf(out,
        "usage: q6_ddot [-m pack|mask] [-r RUNS] [-w WARMUP] [-t THREADS] [-b BLAS_THREADS] [-v] FILE\n"
        "  -m MODE          pack: DDOT over matching rows only (default)\n"
        "                   mask: DDOT over all rows, price set to 0 where the row does not match\n"
        "  -r RUNS          number of measured runs (default: 10)\n"
        "  -w WARMUP        number of unmeasured runs before them (default: 1)\n"
        "  -t THREADS       number of OpenMP threads (default: OMP_NUM_THREADS or all CPUs)\n"
        "  -b BLAS_THREADS  number of threads inside DDOT, OpenBLAS only (default: same as -t)\n"
        "  -v               print the time of every run\n");
}

int main(int argc, char **argv)
{
    int runs = 10, warmup = 1, verbose = 0, mask = 0, blas_threads = 0, opt;

    while ((opt = getopt(argc, argv, "m:r:w:t:b:vh")) != -1) {
        switch (opt) {
        case 'm':
            if (strcmp(optarg, "pack") == 0) {
                mask = 0;
            } else if (strcmp(optarg, "mask") == 0) {
                mask = 1;
            } else {
                fprintf(stderr, "error: invalid value for -m: %s\n", optarg);
                return 2;
            }
            break;
        case 'r': runs = parse_int("-r", optarg, 1, 100000000); break;
        case 'w': warmup = parse_int("-w", optarg, 0, 100000000); break;
        case 't': omp_set_num_threads(parse_int("-t", optarg, 1, 4096)); break;
        case 'b': blas_threads = parse_int("-b", optarg, 1, 4096); break;
        case 'v': verbose = 1; break;
        case 'h': usage(stdout); return 0;
        default:  usage(stderr); return 2;
        }
    }
    if (optind != argc - 1) {
        usage(stderr);
        return 2;
    }

    const int threads = omp_get_max_threads();
    if (openblas_set_num_threads)
        openblas_set_num_threads(blas_threads ? blas_threads : threads);
    else if (blas_threads)
        fprintf(stderr, "warning: -b is ignored because the linked BLAS is not OpenBLAS\n");

    lineitem_t li;
    double t0 = now_sec();
    lineitem_load(argv[optind], &li);
    double load_sec = now_sec() - t0;

    work_t w = {0};
    w.x = alloc_aligned((int64_t)li.n * 8);
    if (!mask) {
        /* 条件に合う行が何行でも足りるように全行分を確保する。
         * 実際に使うメモリは、書き込んだ分だけになる */
        w.y     = alloc_aligned((int64_t)li.n * 8);
        w.tmp_x = alloc_aligned((int64_t)li.n * 8);
        w.tmp_y = alloc_aligned((int64_t)li.n * 8);
        w.count = alloc_aligned((int64_t)(threads + 1) * (int64_t)sizeof *w.count);
    }

    printf("file       : %s\n", argv[optind]);
    printf("scale      : %g\n", (double)li.hdr.sf_milli / 1000.0);
    printf("rows       : %ld\n", li.n);
    printf("threads    : %d\n", threads);
    if (openblas_get_num_threads && openblas_get_config)
        printf("BLAS       : %s, up to %d threads\n",
               openblas_get_config(), openblas_get_num_threads());
    else
        printf("BLAS       : not OpenBLAS (thread count is up to the library)\n");
    if (openblas_get_parallel && openblas_get_num_threads &&
        openblas_get_parallel() == 1 && openblas_get_num_threads() > 1)
        printf("note       : pthread build of OpenBLAS; its threads compete with OpenMP threads.\n"
               "             use the OpenMP build or -b 1 for stable times (see README.md)\n");
    printf("mode       : %s\n", mask ? "mask" : "pack");
    printf("load       : %.3f ms (not included in the times below)\n", load_sec * 1e3);
    printf("runs       : %d (after %d warm-up)\n", runs, warmup);

    double *total_sec  = alloc_aligned((int64_t)runs * (int64_t)sizeof *total_sec);
    double *filter_sec = alloc_aligned((int64_t)runs * (int64_t)sizeof *filter_sec);
    double *ddot_sec   = alloc_aligned((int64_t)runs * (int64_t)sizeof *ddot_sec);
    double revenue = 0.0;
    long len = li.n;

    for (long i = -(long)warmup; i < runs; i++) {
        double start = now_sec();
        if (mask)
            filter_mask(&li, &w);
        else
            len = filter_pack(&li, &w);
        double mid = now_sec();
        revenue = ddot(len, w.x, mask ? li.discount : w.y);
        double end = now_sec();
        if (i >= 0) {
            filter_sec[i] = mid - start;
            ddot_sec[i]   = end - mid;
            total_sec[i]  = end - start;
        }
    }

    printf("DDOT length: %ld\n", len);
    if (verbose)
        for (int i = 0; i < runs; i++)
            printf("run %-6d : %.6f ms (filter %.6f, ddot %.6f)\n",
                   i + 1, total_sec[i] * 1e3, filter_sec[i] * 1e3, ddot_sec[i] * 1e3);
    print_stats("Q6 time", total_sec, runs);
    print_stats("  filter", filter_sec, runs);
    print_stats("  ddot", ddot_sec, runs);
    int bad = check_result(&li, revenue);

    free(total_sec);
    free(filter_sec);
    free(ddot_sec);
    free(w.x);
    free(w.y);
    free(w.tmp_x);
    free(w.tmp_y);
    free(w.count);
    lineitem_free(&li);
    return bad;
}
