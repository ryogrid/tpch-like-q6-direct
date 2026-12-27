/*
 * q6_omp - TPC-H Q6をOpenMPで計算し、繰り返し実行の平均時間と中央値を出力する
 *
 *   q6_omp [-r RUNS] [-w WARMUP] [-t THREADS] [-v] FILE
 */
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "bench_common.h"

/* 計測する処理はこの関数だけ */
static __attribute__((noinline)) double q6(const lineitem_t *li)
{
    const long n = li->n;
    const double *price = li->price;
    const double *discount = li->discount;
    const double *quantity = li->quantity;
    const unsigned char *date_ok = li->date_ok;
    double result = 0.0;

#pragma omp parallel for reduction(+:result)
    for (long i = 0; i < n; i++) {
        if (date_ok[i] &&
            discount[i] >= 0.05 &&
            discount[i] <= 0.07 &&
            quantity[i] < 24.0) {
            result += price[i] * discount[i];
        }
    }
    return result;
}

static void usage(FILE *out)
{
    fprintf(out,
        "usage: q6_omp [-r RUNS] [-w WARMUP] [-t THREADS] [-v] FILE\n"
        "  -r RUNS     number of measured runs (default: 10)\n"
        "  -w WARMUP   number of unmeasured runs before them (default: 1)\n"
        "  -t THREADS  number of OpenMP threads (default: OMP_NUM_THREADS or all CPUs)\n"
        "  -v          print the time of every run\n");
}

int main(int argc, char **argv)
{
    int runs = 10, warmup = 1, verbose = 0, opt;

    while ((opt = getopt(argc, argv, "r:w:t:vh")) != -1) {
        switch (opt) {
        case 'r': runs = parse_int("-r", optarg, 1, 100000000); break;
        case 'w': warmup = parse_int("-w", optarg, 0, 100000000); break;
        case 't': omp_set_num_threads(parse_int("-t", optarg, 1, 4096)); break;
        case 'v': verbose = 1; break;
        case 'h': usage(stdout); return 0;
        default:  usage(stderr); return 2;
        }
    }
    if (optind != argc - 1) {
        usage(stderr);
        return 2;
    }

    lineitem_t li;
    double t0 = now_sec();
    lineitem_load(argv[optind], &li);
    double load_sec = now_sec() - t0;

    printf("file       : %s\n", argv[optind]);
    printf("scale      : %g\n", (double)li.hdr.sf_milli / 1000.0);
    printf("rows       : %ld\n", li.n);
    printf("threads    : %d\n", omp_get_max_threads());
    printf("load       : %.3f ms (not included in the times below)\n", load_sec * 1e3);
    printf("runs       : %d (after %d warm-up)\n", runs, warmup);

    double *sec = alloc_aligned((int64_t)runs * (int64_t)sizeof *sec);
    double revenue = 0.0;

    for (int i = 0; i < warmup; i++)
        revenue = q6(&li);

    for (int i = 0; i < runs; i++) {
        double start = now_sec();
        revenue = q6(&li);
        double end = now_sec();
        sec[i] = end - start;
    }

    if (verbose)
        for (int i = 0; i < runs; i++)
            printf("run %-6d : %.6f ms\n", i + 1, sec[i] * 1e3);
    print_stats("Q6 time", sec, runs);
    int bad = check_result(&li, revenue);

    free(sec);
    lineitem_free(&li);
    return bad;
}
