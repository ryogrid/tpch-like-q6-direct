/* filter_scalar.c - 元のDDOT版と同じ、1行ずつの絞り込み */
#include "filter.h"

long filter_scalar(const double *price, const double *discount, const double *quantity,
                   const unsigned char *date_ok, long n, double *out_price, double *out_discount)
{
    long k = 0;
    for (long i = 0; i < n; i++) {
        if (date_ok[i] &&
            discount[i] >= 0.05 &&
            discount[i] <= 0.07 &&
            quantity[i] < 24.0) {
            out_price[k] = price[i];
            out_discount[k] = discount[i];
            k++;
        }
    }
    return k;
}
