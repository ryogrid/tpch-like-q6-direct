#!/bin/bash
# 改良を速く回すための道具: ビルド(約1秒) -> SF 0.1で答えを確認 -> SF 10で計測
#   ./go.sh [回数] ['@(g6_111L_8k|bw_all)' のような名前のパターン]
#   CPUONLY=1 を付けると、キャッシュに載る小さいデータでも測り、計算だけの速さを見る
cd "$(dirname "$0")"; set -e
export OMP_PROC_BIND=true CH=${CH:-262144}
make -s -C .. gen_lineitem; mkdir -p ../data
for s in 0.02 0.1 10; do [ -f ../data/lineitem_sf$s.bin ] || ../gen_lineitem -s $s -o ../data/lineitem_sf$s.bin >/dev/null; done
F="-O3 -march=native -std=gnu11 -fopenmp $(pkg-config --cflags openblas 2>/dev/null)"
L="$(pkg-config --libs openblas 2>/dev/null || echo -lopenblas) -lm"
gcc $F -c kernels.c -o kernels.o; gcc $F -o lab lab.c kernels.o ../src/bench_common.c $L
P=${2:-*}
if ./lab ../data/lineitem_sf0.1.bin 3 "$P" thp | grep BAD; then exit 1; fi
if [ -n "$CPUONLY" ]; then ./lab ../data/lineitem_sf0.02.bin 4001 "$P" thp | grep -v '^#' | sed 's/^/cache /'; fi
./lab ../data/lineitem_sf10.bin "${1:-9}" "$P" thp
