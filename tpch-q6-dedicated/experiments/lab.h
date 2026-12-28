#pragma once
#define _GNU_SOURCE
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// 1ブロック(nは64の倍数とは限らない, 先頭は64行境界)を絞り込み、px/pdへ詰めて件数を返す
typedef long (*filt_t)(const double*restrict price,const double*restrict disc,const double*restrict qty,const uint8_t*restrict ok,long n,double*restrict px,double*restrict pd);
typedef struct {const char*name; filt_t f; long block;} kern_t;
extern const kern_t kernels[]; 
