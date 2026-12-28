# TPC-H Q6 専用最適化版 (絞り込みはAVX-512、内積はBLASのDDOT)
#
#   make                    ビルド
#   make run SF=10 RUNS=20  データがなければ生成し、計測する
#   make compare SF=10      元のOpenMP版、DDOT版と交互に測って並べる
#   make check              選ばれる行と答えを確かめる
#   make asm                絞り込みのアセンブラを filter_avx512.s に出力する
#   make clean / distclean  ビルド結果の削除 / 生成データも含めて削除

CC      = gcc
CFLAGS  = -O3 -std=gnu11 -Wall -Wextra -fopenmp $(EXTRA_CFLAGS)
LDLIBS  = -lm

# 絞り込みのファイルにだけ、ビルドするマシンのCPUに合わせた命令を使う。
# ほかのCPU向けに作るときは ARCH=-march=icelake-server のように指定する
ARCH    = -march=native

# BLASの場所。既定はOpenBLAS。ほかのBLASを使うときはこの2つを指定する
BLAS_CFLAGS := $(shell pkg-config --cflags openblas 2>/dev/null)
BLAS_LIBS   := $(or $(shell pkg-config --libs openblas 2>/dev/null),-lopenblas)

SF      = 1
RUNS    = 20
THREADS =
DATA    = data/lineitem_sf$(SF).bin
OPTS    = -r $(RUNS) $(if $(THREADS),-t $(THREADS))

.PHONY: all data run compare check asm clean distclean
.DELETE_ON_ERROR:

all: gen_lineitem q6_dedicated test_filter

HDRS = src/bench_common.h src/lineitem_file.h src/filter.h

build/%.o: src/%.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(BLAS_CFLAGS) -c -o $@ $<

build/filter_avx512.o: src/filter_avx512.c $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(ARCH) -c -o $@ $<

gen_lineitem: build/gen_lineitem.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(LDLIBS)

q6_dedicated: build/q6_dedicated.o build/bench_common.o build/filter_avx512.o build/filter_scalar.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(BLAS_LIBS) $(LDLIBS)

test_filter: build/test_filter.o build/bench_common.o build/filter_avx512.o build/filter_scalar.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(LDLIBS)

data: $(DATA)

data/lineitem_sf%.bin: | gen_lineitem
	@mkdir -p data
	./gen_lineitem -s $* -o $@

run: q6_dedicated $(DATA)
	./q6_dedicated $(OPTS) $(DATA)

compare: q6_dedicated $(DATA)
	./q6_dedicated -c $(OPTS) $(DATA)

# SF 0.01 と 0.1 の答えは、DuckDBがdbgenのデータに対して公開している値
check: q6_dedicated test_filter data/lineitem_sf0.01.bin data/lineitem_sf0.1.bin
	./test_filter
	./test_filter data/lineitem_sf0.01.bin
	./test_filter data/lineitem_sf0.1.bin
	@set -e; for t in 1 2 3 4 7; do \
	  for f in "0.01 1193053.2253" "0.1 11803420.2534"; do \
	    set -- $$f; \
	    ./q6_dedicated -t $$t -r 3 data/lineitem_sf$$1.bin > data/check.txt || { cat data/check.txt; exit 1; }; \
	    grep -q "^revenue *: $$2\$$" data/check.txt; \
	    echo "SF $$1, $$t threads: $$2 OK"; \
	  done; \
	done; rm -f data/check.txt; echo "check passed"

asm: filter_avx512.s
filter_avx512.s: src/filter_avx512.c $(HDRS)
	$(CC) $(CFLAGS) $(ARCH) -fverbose-asm -S -o $@ $<

clean:
	rm -rf build gen_lineitem q6_dedicated test_filter filter_avx512.s experiments/lab experiments/kernels.o

distclean: clean
	rm -rf data
