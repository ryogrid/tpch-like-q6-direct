# TPC-H Q6 OpenMPベンチマーク
#
#   make                    ビルド
#   make run SF=1 RUNS=20   データがなければ生成し、計測する
#   make check              小さいデータで結果を公開されている答えと比べる
#   make clean / distclean  ビルド結果の削除 / 生成データも含めて削除

CC      = gcc
CFLAGS  = -O3 -std=gnu11 -Wall -Wextra -fopenmp $(EXTRA_CFLAGS)
LDLIBS  = -lm

SF      = 1
RUNS    = 10
THREADS =
DATA    = data/lineitem_sf$(SF).bin

.PHONY: all data run check clean distclean
.DELETE_ON_ERROR:

all: gen_lineitem q6_omp

gen_lineitem: src/gen_lineitem.c src/lineitem_file.h
	$(CC) $(CFLAGS) -o $@ src/gen_lineitem.c $(LDFLAGS) $(LDLIBS)

q6_omp: src/q6_omp.c src/bench_common.c src/bench_common.h src/lineitem_file.h
	$(CC) $(CFLAGS) -o $@ src/q6_omp.c src/bench_common.c $(LDFLAGS) $(LDLIBS)

data: $(DATA)

data/lineitem_sf%.bin: | gen_lineitem
	@mkdir -p data
	./gen_lineitem -s $* -o $@

run: q6_omp $(DATA)
	./q6_omp -r $(RUNS) $(if $(THREADS),-t $(THREADS)) $(DATA)

# SF 0.01 と 0.1 の答えは、DuckDBがdbgenのデータに対して公開している値
check: q6_omp data/lineitem_sf0.01.bin data/lineitem_sf0.1.bin
	./q6_omp -r 3 data/lineitem_sf0.01.bin | tee data/check.txt
	grep -q '^revenue *: 1193053.2253$$' data/check.txt
	./q6_omp -r 3 data/lineitem_sf0.1.bin | tee data/check.txt
	grep -q '^revenue *: 11803420.2534$$' data/check.txt
	@rm -f data/check.txt
	@echo "check passed"

clean:
	rm -f gen_lineitem q6_omp

distclean: clean
	rm -rf data
