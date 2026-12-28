/* bench_common.c - データの読み込み、時間計測、統計(Q6プログラムの共通部分) */
#define _GNU_SOURCE
#include "bench_common.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define ROWS_PER_BLOCK 65536L

static void die(const char *path, const char *why)
{
    fprintf(stderr, "error: %s: %s\n", path, why);
    exit(1);
}

/* 大きな配列は2MB境界に揃え、2MBのページ(Transparent Huge Page)を使うようOSに頼む。
 * とびとびに読むので、4KBのページのままだとアドレス変換(TLB)の外れが増える */
#define HUGE_PAGE (2L << 20)
static int use_huge_pages = 1;

void set_huge_pages(int on)
{
    use_huge_pages = on;
}

void *alloc_aligned(int64_t bytes)
{
    void *p = NULL;
    int huge = use_huge_pages && bytes >= HUGE_PAGE;
    size_t size = bytes > 0 ? (size_t)bytes : 64;
    if (huge)
        size = (size + HUGE_PAGE - 1) / HUGE_PAGE * HUGE_PAGE;
    if (posix_memalign(&p, huge ? HUGE_PAGE : 64, size) != 0) {
        fprintf(stderr, "error: cannot allocate %.1f MB\n", (double)bytes / 1e6);
        exit(1);
    }
    if (huge)
        madvise(p, size, MADV_HUGEPAGE);    /* 失敗しても動作は変わらない */
    return p;
}

static void read_at(int fd, const char *path, void *buf, int64_t len, int64_t off)
{
    char *p = buf;
    while (len > 0) {
        ssize_t r = pread(fd, p, (size_t)len, (off_t)off);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            die(path, strerror(errno));
        }
        if (r == 0)
            die(path, "unexpected end of file");
        p += r;
        off += r;
        len -= r;
    }
}

void lineitem_load(const char *path, lineitem_t *li)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        die(path, strerror(errno));

    struct stat st;
    if (fstat(fd, &st) != 0)
        die(path, strerror(errno));
    if (st.st_size < (off_t)sizeof li->hdr)
        die(path, "not a lineitem file made by gen_lineitem");
    read_at(fd, path, &li->hdr, sizeof li->hdr, 0);

    const li_header_t *h = &li->hdr;
    if (memcmp(h->magic, LI_MAGIC, sizeof h->magic) != 0)
        die(path, "not a lineitem file made by gen_lineitem (or generation was interrupted)");
    if (h->version != LI_VERSION || h->endian_tag != LI_ENDIAN_TAG)
        die(path, "unsupported file version or byte order");
    if (h->nrows < 0 || st.st_size != (off_t)(h->col_offset[LI_COL_SHIPDATE] + h->nrows * 4))
        die(path, "file size does not match its header");

    const long n = (long)h->nrows;
    li->n = n;
    li->price    = alloc_aligned((int64_t)n * 8);
    li->discount = alloc_aligned((int64_t)n * 8);
    li->quantity = alloc_aligned((int64_t)n * 8);
    li->date_ok  = alloc_aligned(n);

    /* 計算時のschedule(static)とほぼ同じ分け方で各スレッドが最初に書き込むので、
     * NUMA機でもデータが計算するスレッドの近くのメモリに載りやすい */
    const long nblocks = (n + ROWS_PER_BLOCK - 1) / ROWS_PER_BLOCK;
#pragma omp parallel
    {
        int32_t *ship = alloc_aligned(ROWS_PER_BLOCK * 4);
#pragma omp for schedule(static)
        for (long b = 0; b < nblocks; b++) {
            long i0 = b * ROWS_PER_BLOCK;
            long m = n - i0 < ROWS_PER_BLOCK ? n - i0 : ROWS_PER_BLOCK;
            read_at(fd, path, li->price + i0,    m * 8, h->col_offset[LI_COL_PRICE]    + i0 * 8);
            read_at(fd, path, li->discount + i0, m * 8, h->col_offset[LI_COL_DISCOUNT] + i0 * 8);
            read_at(fd, path, li->quantity + i0, m * 8, h->col_offset[LI_COL_QUANTITY] + i0 * 8);
            read_at(fd, path, ship,              m * 4, h->col_offset[LI_COL_SHIPDATE] + i0 * 4);
            for (long j = 0; j < m; j++)
                li->date_ok[i0 + j] = ship[j] >= DAY_1994_01_01 && ship[j] < DAY_1995_01_01;
        }
        free(ship);
    }
    close(fd);
}

void lineitem_free(lineitem_t *li)
{
    free(li->price);
    free(li->discount);
    free(li->quantity);
    free(li->date_ok);
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

void print_stats(const char *label, const double *sec, int n)
{
    double *s = alloc_aligned((int64_t)n * (int64_t)sizeof *s);
    double sum = 0.0;
    memcpy(s, sec, (size_t)n * sizeof *s);
    qsort(s, (size_t)n, sizeof *s, cmp_double);
    for (int i = 0; i < n; i++)
        sum += s[i];
    /* 偶数回のときは中央の2つの平均 */
    double median = n % 2 ? s[n / 2] : (s[n / 2 - 1] + s[n / 2]) / 2.0;
    printf("%-10s : mean %.6f ms, median %.6f ms, min %.6f ms, max %.6f ms\n",
           label, sum / n * 1e3, median * 1e3, s[0] * 1e3, s[n - 1] * 1e3);
    free(s);
}

int check_result(const lineitem_t *li, double revenue)
{
    double exact = (double)li->hdr.q6_revenue_e4 / 10000.0;
    int ok = fabs(revenue - exact) <= 1e-9 * fabs(exact);
    printf("revenue    : %.4f\n", revenue);
    printf("check      : %s (exact answer from generator: %.4f)\n", ok ? "OK" : "MISMATCH", exact);
    return ok ? 0 : 1;
}

int parse_int(const char *name, const char *text, int lo, int hi)
{
    char *end;
    errno = 0;
    long v = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "error: invalid value for %s: %s\n", name, text);
        exit(2);
    }
    return (int)v;
}
