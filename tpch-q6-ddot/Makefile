# TPC-H Q6 ベンチマーク (内積をBLASのDDOTで計算する版)
#
#   make                    ビルド
#   make run SF=1 RUNS=20   データがなければ生成し、計測する (MODE=pack または mask)
#   make check              小さいデータで結果を公開されている答えと比べる
#   make clean / distclean  ビルド結果の削除 / 生成データも含めて削除

CC      = gcc
CFLAGS  = -O3 -std=gnu11 -Wall -Wextra -fopenmp $(EXTRA_CFLAGS)
LDLIBS  = -lm

# BLASの場所。既定はOpenBLAS。ほかのBLASを使うときはこの2つを指定する
BLAS_CFLAGS := $(shell pkg-config --cflags openblas 2>/dev/null)
BLAS_LIBS   := $(or $(shell pkg-config --libs openblas 2>/dev/null),-lopenblas)

SF      = 1
RUNS    = 10
THREADS =
MODE    = pack
DATA    = data/lineitem_sf$(SF).bin

.PHONY: all data run check clean distclean
.DELETE_ON_ERROR:

all: gen_lineitem q6_ddot

gen_lineitem: src/gen_lineitem.c src/lineitem_file.h
	$(CC) $(CFLAGS) -o $@ src/gen_lineitem.c $(LDFLAGS) $(LDLIBS)

q6_ddot: src/q6_ddot.c src/bench_common.c src/bench_common.h src/lineitem_file.h
	$(CC) $(CFLAGS) $(BLAS_CFLAGS) -o $@ src/q6_ddot.c src/bench_common.c $(LDFLAGS) $(BLAS_LIBS) $(LDLIBS)

data: $(DATA)

data/lineitem_sf%.bin: | gen_lineitem
	@mkdir -p data
	./gen_lineitem -s $* -o $@

run: q6_ddot $(DATA)
	./q6_ddot -m $(MODE) -r $(RUNS) $(if $(THREADS),-t $(THREADS)) $(DATA)

# SF 0.01 と 0.1 の答えは、DuckDBがdbgenのデータに対して公開している値
check: q6_ddot data/lineitem_sf0.01.bin data/lineitem_sf0.1.bin
	@set -e; for m in pack mask; do \
	  for t in "0.01 1193053.2253" "0.1 11803420.2534"; do \
	    set -- $$t; \
	    ./q6_ddot -m $$m -r 3 data/lineitem_sf$$1.bin > data/check.txt || { cat data/check.txt; exit 1; }; \
	    cat data/check.txt; echo; \
	    grep -q "^revenue *: $$2\$$" data/check.txt; \
	  done; \
	done; rm -f data/check.txt; echo "check passed"

clean:
	rm -f gen_lineitem q6_ddot

distclean: clean
	rm -rf data
