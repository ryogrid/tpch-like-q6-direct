/*
 * gen_lineitem - TPC-H lineitemのうち、Q6が使う4列を生成するツール
 *
 *   gen_lineitem -s SF [-o FILE] [-t THREADS]
 *
 * 公式ツールdbgenと同じ乱数の方式(Park-Millerの線形合同法、列ごとの初期値、
 * 1注文あたり7個ずつの消費)で値を作るので、dbgenと同じ行・同じ順になる。
 * コードは新規に書いたもので、dbgenのソースは含まない。
 *
 * 線形合同法は k 個先の状態を直接計算できるので、注文をブロックに分けて
 * 並列に生成し、行の位置を前もって求めてpwriteで書き込む。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include "lineitem_file.h"

#define RNG_MOD   2147483647LL
#define RNG_MUL   16807LL

/* 列ごとの乱数の初期値 */
#define SEED_ORDERDATE  1066728069LL
#define SEED_LINECOUNT  1434868289LL
#define SEED_QUANTITY    209208115LL
#define SEED_DISCOUNT    554590007LL
#define SEED_PARTKEY    1808217256LL
#define SEED_SHIPDATE   1769349045LL

#define MAX_LINES        7          /* 1注文あたりの明細は1..7行 */
#define ORDERDATE_DAYS   2406       /* 1992-01-01 .. 1998-08-02 */
#define SHIP_DELAY_MAX   121        /* l_shipdate = o_orderdate + 1..121日 */

#define ORDERS_PER_BLOCK 16384
#define MAX_SF           10000.0

static int64_t rng_skip(int64_t seed, int64_t steps)
{
    int64_t mul = RNG_MUL;
    while (steps > 0) {
        if (steps & 1)
            seed = seed * mul % RNG_MOD;
        mul = mul * mul % RNG_MOD;
        steps >>= 1;
    }
    return seed;
}

/* lo..hi の一様な整数 */
static inline int64_t rng_int(int64_t *state, int64_t lo, int64_t hi)
{
    *state = *state * RNG_MUL % RNG_MOD;
    return lo + (int64_t)((double)*state / (double)RNG_MOD * (double)(hi - lo + 1));
}

/* p_retailprice (セント単位)。仕様のとおりpartkeyだけで決まる */
static inline int64_t retail_price_cents(int64_t partkey)
{
    return 90000 + (partkey / 10) % 20001 + 100 * (partkey % 1000);
}

static void die(const char *what)
{
    fprintf(stderr, "gen_lineitem: %s: %s\n", what, strerror(errno));
    exit(1);
}

static void write_at(int fd, const void *buf, int64_t len, int64_t off)
{
    const char *p = buf;
    while (len > 0) {
        ssize_t w = pwrite(fd, p, (size_t)len, (off_t)off);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            die("write");
        }
        p += w;
        off += w;
        len -= w;
    }
}

static void *xmalloc(size_t size)
{
    void *p = malloc(size);
    if (!p)
        die("malloc");
    return p;
}

static void usage(FILE *out)
{
    fprintf(out,
        "usage: gen_lineitem -s SF [-o FILE] [-t THREADS]\n"
        "  -s SF       scale factor, 0.001 .. 10000 in steps of 0.001 (1 = about 6M rows)\n"
        "  -o FILE     output file (default: lineitem_sf<SF>.bin)\n"
        "  -t THREADS  number of threads (default: OpenMP default)\n");
}

int main(int argc, char **argv)
{
    double sf = 0.0;
    const char *path = NULL;
    char default_path[64];
    int opt;

    while ((opt = getopt(argc, argv, "s:o:t:h")) != -1) {
        char *end;
        switch (opt) {
        case 's':
            sf = strtod(optarg, &end);
            if (*end != '\0' || !(sf >= 0.001 && sf <= MAX_SF)) {
                fprintf(stderr, "gen_lineitem: invalid scale factor: %s\n", optarg);
                return 2;
            }
            break;
        case 'o':
            path = optarg;
            break;
        case 't': {
            long t = strtol(optarg, &end, 10);
            if (*end != '\0' || t < 1 || t > 4096) {
                fprintf(stderr, "gen_lineitem: invalid thread count: %s\n", optarg);
                return 2;
            }
            omp_set_num_threads((int)t);
            break;
        }
        case 'h':
            usage(stdout);
            return 0;
        default:
            usage(stderr);
            return 2;
        }
    }
    if (sf == 0.0 || optind != argc) {
        usage(stderr);
        return 2;
    }

    const int64_t sf_milli = llround(sf * 1000.0);
    if (fabs(sf * 1000.0 - (double)sf_milli) > 1e-6) {
        fprintf(stderr, "gen_lineitem: scale factor must be a multiple of 0.001\n");
        return 2;
    }
    if (!path) {
        snprintf(default_path, sizeof default_path, "lineitem_sf%g.bin", sf);
        path = default_path;
    }

    const int64_t norders = 1500 * sf_milli;    /* SF x 1,500,000 */
    const int64_t nparts  = 200 * sf_milli;     /* SF x   200,000 */
    const int64_t nblocks = (norders + ORDERS_PER_BLOCK - 1) / ORDERS_PER_BLOCK;

    /* 1回目: ブロックごとの行数を数え、各ブロックの書き込み開始行を決める */
    int64_t *first_row = xmalloc((size_t)(nblocks + 1) * sizeof *first_row);
    first_row[0] = 0;
#pragma omp parallel for schedule(static)
    for (int64_t b = 0; b < nblocks; b++) {
        int64_t o0 = b * ORDERS_PER_BLOCK;
        int64_t o1 = o0 + ORDERS_PER_BLOCK < norders ? o0 + ORDERS_PER_BLOCK : norders;
        int64_t s = rng_skip(SEED_LINECOUNT, o0);
        int64_t rows = 0;
        for (int64_t o = o0; o < o1; o++)
            rows += rng_int(&s, 1, MAX_LINES);
        first_row[b + 1] = rows;
    }
    for (int64_t b = 0; b < nblocks; b++)
        first_row[b + 1] += first_row[b];
    const int64_t n = first_row[nblocks];

    li_header_t hdr;
    memset(&hdr, 0, sizeof hdr);
    memcpy(hdr.magic, LI_MAGIC, sizeof hdr.magic);
    hdr.version = LI_VERSION;
    hdr.endian_tag = LI_ENDIAN_TAG;
    hdr.nrows = n;
    hdr.sf_milli = sf_milli;
    hdr.col_offset[LI_COL_PRICE]    = LI_ALIGN;
    hdr.col_offset[LI_COL_DISCOUNT] = li_align_up(hdr.col_offset[LI_COL_PRICE] + n * 8);
    hdr.col_offset[LI_COL_QUANTITY] = li_align_up(hdr.col_offset[LI_COL_DISCOUNT] + n * 8);
    hdr.col_offset[LI_COL_SHIPDATE] = li_align_up(hdr.col_offset[LI_COL_QUANTITY] + n * 8);
    const int64_t file_size = hdr.col_offset[LI_COL_SHIPDATE] + n * 4;

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        die(path);
    if (ftruncate(fd, (off_t)file_size) != 0)
        die("ftruncate");

    /* 2回目: 値を作って書く */
    int64_t q6_rows = 0, q6_revenue_e4 = 0;
#pragma omp parallel reduction(+ : q6_rows, q6_revenue_e4)
    {
        const size_t cap = (size_t)ORDERS_PER_BLOCK * MAX_LINES;
        double  *price    = xmalloc(cap * sizeof *price);
        double  *discount = xmalloc(cap * sizeof *discount);
        double  *quantity = xmalloc(cap * sizeof *quantity);
        int32_t *shipdate = xmalloc(cap * sizeof *shipdate);

#pragma omp for schedule(dynamic)
        for (int64_t b = 0; b < nblocks; b++) {
            int64_t o0 = b * ORDERS_PER_BLOCK;
            int64_t o1 = o0 + ORDERS_PER_BLOCK < norders ? o0 + ORDERS_PER_BLOCK : norders;
            int64_t s_date = rng_skip(SEED_ORDERDATE, o0);
            int64_t s_cnt  = rng_skip(SEED_LINECOUNT, o0);
            int64_t s_qty  = rng_skip(SEED_QUANTITY, o0 * MAX_LINES);
            int64_t s_disc = rng_skip(SEED_DISCOUNT, o0 * MAX_LINES);
            int64_t s_part = rng_skip(SEED_PARTKEY,  o0 * MAX_LINES);
            int64_t s_ship = rng_skip(SEED_SHIPDATE, o0 * MAX_LINES);
            int64_t k = 0;

            for (int64_t o = o0; o < o1; o++) {
                int64_t orderdate = DAY_1992_01_01 + rng_int(&s_date, 0, ORDERDATE_DAYS - 1);
                int64_t lines = rng_int(&s_cnt, 1, MAX_LINES);

                /* 使わない分も乱数を進め、どの注文も7個ずつ消費させる */
                for (int64_t l = 0; l < MAX_LINES; l++) {
                    int64_t qty   = rng_int(&s_qty, 1, 50);
                    int64_t disc  = rng_int(&s_disc, 0, 10);        /* パーセント */
                    int64_t part  = rng_int(&s_part, 1, nparts);
                    int64_t ship  = orderdate + rng_int(&s_ship, 1, SHIP_DELAY_MAX);
                    if (l >= lines)
                        continue;
                    int64_t cents = qty * retail_price_cents(part);

                    /* k/100.0 は最も近いdoubleに丸められ、リテラルの0.05や0.07と
                     * 同じビット列になるので、Q6の境界の比較が正しく当たる */
                    price[k]    = (double)cents / 100.0;
                    discount[k] = (double)disc / 100.0;
                    quantity[k] = (double)qty;
                    shipdate[k] = (int32_t)ship;
                    k++;

                    if (ship >= DAY_1994_01_01 && ship < DAY_1995_01_01 &&
                        disc >= 5 && disc <= 7 && qty < 24) {
                        q6_rows++;
                        q6_revenue_e4 += cents * disc;
                    }
                }
            }

            int64_t r = first_row[b];
            write_at(fd, price,    k * 8, hdr.col_offset[LI_COL_PRICE]    + r * 8);
            write_at(fd, discount, k * 8, hdr.col_offset[LI_COL_DISCOUNT] + r * 8);
            write_at(fd, quantity, k * 8, hdr.col_offset[LI_COL_QUANTITY] + r * 8);
            write_at(fd, shipdate, k * 4, hdr.col_offset[LI_COL_SHIPDATE] + r * 4);
        }
        free(price);
        free(discount);
        free(quantity);
        free(shipdate);
    }

    /* ヘッダは最後に書く。途中で止まったファイルは読み込み時に弾かれる */
    hdr.q6_rows = q6_rows;
    hdr.q6_revenue_e4 = q6_revenue_e4;
    write_at(fd, &hdr, sizeof hdr, 0);
    if (close(fd) != 0)
        die("close");
    free(first_row);

    printf("file       : %s\n", path);
    printf("scale      : %g\n", sf);
    printf("rows       : %lld\n", (long long)n);
    printf("file size  : %.1f MB\n", (double)file_size / 1e6);
    printf("Q6 answer  : %lld.%04lld (%lld rows match)\n",
           (long long)(q6_revenue_e4 / 10000), (long long)(q6_revenue_e4 % 10000),
           (long long)q6_rows);
    return 0;
}
