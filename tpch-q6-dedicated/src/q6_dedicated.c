/*
 * q6_dedicated - TPC-H Q6。絞り込みをAVX-512で高速化した専用版。内積はBLASのDDOT
 *
 *   q6_dedicated [-c] [-r RUNS] [-w WARMUP] [-t THREADS] [-H] [-v] FILE
 *
 * FILTER_BLOCK行ごとに「絞り込み -> DDOT」を行う。詰めた配列がL1キャッシュに載ったまま
 * DDOTに渡るので、全体を1本に詰め直すためのコピーが要らない。
 * -c を付けると、元のOpenMP版、元のDDOT版(pack)と交互に測り、並べて出力する。
 */
#include <cblas.h>
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bench_common.h"
#include "filter.h"

/* スレッドに配る単位。小さな単位で配り、遅れたスレッドの分をほかのスレッドが引き受ける */
#define CHUNK_ROWS (32L * FILTER_BLOCK)

typedef struct {
    double *x, *y;              /* 元のDDOT版が使う、全体を詰めた配列 */
    double *tmp_x, *tmp_y;
    long   *count;
    double *partial;            /* 専用版の、単位ごとの部分和 */
} work_t;

/* ---- 専用版 ---- */
static __attribute__((noinline)) double q6_dedicated(const lineitem_t *li, work_t *w, long *rows)
{
    const long n = li->n;
    const long chunks = (n + CHUNK_ROWS - 1) / CHUNK_ROWS;
    double *partial = w->partial;
    long total = 0;

#pragma omp parallel reduction(+ : total)
    {
        double px[FILTER_BLOCK + FILTER_SLACK] __attribute__((aligned(64)));
        double pd[FILTER_BLOCK + FILTER_SLACK] __attribute__((aligned(64)));

#pragma omp for schedule(dynamic, 1)
        for (long c = 0; c < chunks; c++) {
            const long lo = c * CHUNK_ROWS;
            const long hi = lo + CHUNK_ROWS < n ? lo + CHUNK_ROWS : n;
            double sum = 0.0;
            for (long i = lo; i < hi; i += FILTER_BLOCK) {
                long m = hi - i < FILTER_BLOCK ? hi - i : FILTER_BLOCK;
                long k = filter_avx512(li->price + i, li->discount + i, li->quantity + i,
                                       li->date_ok + i, m, px, pd);
                sum += cblas_ddot((int)k, px, 1, pd, 1);
                total += k;
            }
            partial[c] = sum;
        }
    }
    /* 部分和は行の順に足す。スレッド数や割り当てが変わっても、末尾の桁まで同じ答えになる */
    double result = 0.0;
    for (long c = 0; c < chunks; c++)
        result += partial[c];
    *rows = total;
    return result;
}

/* ---- 比較用: 元のOpenMP版と同じループ ---- */
static __attribute__((noinline)) double q6_omp(const lineitem_t *li, work_t *w, long *rows)
{
    const long n = li->n;
    const double *price = li->price;
    const double *discount = li->discount;
    const double *quantity = li->quantity;
    const unsigned char *date_ok = li->date_ok;
    double result = 0.0;
    (void)w;

#pragma omp parallel for reduction(+:result)
    for (long i = 0; i < n; i++) {
        if (date_ok[i] &&
            discount[i] >= 0.05 &&
            discount[i] <= 0.07 &&
            quantity[i] < 24.0) {
            result += price[i] * discount[i];
        }
    }
    *rows = li->hdr.q6_rows;    /* このループは件数を数えない */
    return result;
}

/* ---- 比較用: 元のDDOT版(pack)と同じ処理 ---- */
static __attribute__((noinline)) double q6_ddot_pack(const lineitem_t *li, work_t *w, long *rows)
{
    const long n = li->n;
    long total = 0;

#pragma omp parallel
    {
        const int nt = omp_get_num_threads();
        const int id = omp_get_thread_num();
        const long lo = (long)((__int128)n * id / nt);
        const long hi = (long)((__int128)n * (id + 1) / nt);
        double *tx = w->tmp_x + lo;
        double *ty = w->tmp_y + lo;
        long k = filter_scalar(li->price + lo, li->discount + lo, li->quantity + lo,
                               li->date_ok + lo, hi - lo, tx, ty);
        w->count[id + 1] = k;
#pragma omp barrier
#pragma omp single
        {
            w->count[0] = 0;
            for (int t = 0; t < nt; t++)
                w->count[t + 1] += w->count[t];
            total = w->count[nt];
        }
        memcpy(w->x + w->count[id], tx, (size_t)k * sizeof *tx);
        memcpy(w->y + w->count[id], ty, (size_t)k * sizeof *ty);
    }
    *rows = total;
    return cblas_ddot((int)total, w->x, 1, w->y, 1);
}

typedef double (*q6_fn)(const lineitem_t *, work_t *, long *);

static const struct {
    const char *name;
    q6_fn run;
} versions[] = {
    { "dedicated", q6_dedicated },
    { "openmp",    q6_omp },
    { "ddot-pack", q6_ddot_pack },
};
#define NVERSIONS ((int)(sizeof versions / sizeof versions[0]))

static void check_cpu(void)
{
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw") ||
        !__builtin_cpu_supports("avx512dq") || !__builtin_cpu_supports("avx512vbmi2") ||
        !__builtin_cpu_supports("bmi2")) {
        fprintf(stderr, "error: this CPU does not have AVX-512 F/BW/DQ/VBMI2 and BMI2\n");
        exit(1);
    }
}

static void usage(FILE *out)
{
    fprintf(out,
        "usage: q6_dedicated [-c] [-r RUNS] [-w WARMUP] [-t THREADS] [-H] [-v] FILE\n"
        "  -c          also run the original OpenMP and DDOT (pack) versions, in turn\n"
        "  -r RUNS     number of measured runs of each version (default: 10)\n"
        "  -w WARMUP   number of unmeasured runs before them (default: 1)\n"
        "  -t THREADS  number of threads (default: OMP_NUM_THREADS or all CPUs)\n"
        "  -H          do not ask for 2 MB pages\n"
        "  -v          print the time of every run\n");
}

int main(int argc, char **argv)
{
    int runs = 10, warmup = 1, verbose = 0, nver = 1, huge = 1, opt;

    while ((opt = getopt(argc, argv, "cr:w:t:Hvh")) != -1) {
        switch (opt) {
        case 'c': nver = NVERSIONS; break;
        case 'r': runs = parse_int("-r", optarg, 1, 100000000); break;
        case 'w': warmup = parse_int("-w", optarg, 0, 100000000); break;
        case 't': omp_set_num_threads(parse_int("-t", optarg, 1, 4096)); break;
        case 'H': huge = 0; break;
        case 'v': verbose = 1; break;
        case 'h': usage(stdout); return 0;
        default:  usage(stderr); return 2;
        }
    }
    if (optind != argc - 1) {
        usage(stderr);
        return 2;
    }
    check_cpu();
    set_huge_pages(huge);

    lineitem_t li;
    double t0 = now_sec();
    lineitem_load(argv[optind], &li);
    double load_sec = now_sec() - t0;

    if (nver > 1 && li.n > 2147483647L) {
        fprintf(stderr, "error: -c supports up to 2^31-1 rows\n");
        return 2;
    }

    const int threads = omp_get_max_threads();
    work_t w = {0};
    w.partial = alloc_aligned((li.n / CHUNK_ROWS + 1) * (int64_t)sizeof(double));
    if (nver > 1) {
        w.x     = alloc_aligned((int64_t)li.n * 8);
        w.y     = alloc_aligned((int64_t)li.n * 8);
        w.tmp_x = alloc_aligned((int64_t)li.n * 8);
        w.tmp_y = alloc_aligned((int64_t)li.n * 8);
        w.count = alloc_aligned((int64_t)(threads + 1) * (int64_t)sizeof *w.count);
    }

    printf("file       : %s\n", argv[optind]);
    printf("scale      : %g\n", (double)li.hdr.sf_milli / 1000.0);
    printf("rows       : %ld\n", li.n);
    printf("threads    : %d\n", threads);
    printf("pages      : %s\n", huge ? "2 MB requested" : "default");
    printf("load       : %.3f ms (not included in the times below)\n", load_sec * 1e3);
    printf("runs       : %d (after %d warm-up)\n", runs, warmup);

    double *sec[NVERSIONS];
    double revenue[NVERSIONS] = {0};
    long rows[NVERSIONS] = {0};
    for (int v = 0; v < nver; v++)
        sec[v] = alloc_aligned((int64_t)runs * (int64_t)sizeof(double));

    /* 版を1回ずつ順番に実行する。マシンの速さが途中で変わっても、どの版にも同じように影響する */
    for (long i = -(long)warmup; i < runs; i++)
        for (int v = 0; v < nver; v++) {
            double start = now_sec();
            revenue[v] = versions[v].run(&li, &w, &rows[v]);
            double end = now_sec();
            if (i >= 0)
                sec[v][i] = end - start;
        }

    int bad = 0;
    if (verbose)
        for (int i = 0; i < runs; i++) {
            printf("run %-6d :", i + 1);
            for (int v = 0; v < nver; v++)
                printf(" %s %.6f ms", versions[v].name, sec[v][i] * 1e3);
            printf("\n");
        }
    for (int v = 0; v < nver; v++) {
        if (nver > 1)
            printf("[%s]\n", versions[v].name);
        print_stats("Q6 time", sec[v], runs);
        bad |= check_result(&li, revenue[v]);
        if (rows[v] != li.hdr.q6_rows) {
            printf("check      : MISMATCH (%ld rows selected, expected %lld)\n",
                   rows[v], (long long)li.hdr.q6_rows);
            bad = 1;
        }
        free(sec[v]);
    }
    free(w.x);
    free(w.y);
    free(w.tmp_x);
    free(w.tmp_y);
    free(w.count);
    free(w.partial);
    lineitem_free(&li);
    return bad;
}
