# TPC-H Q6 ベンチマーク（OpenMP版 / BLAS DDOT版）

TPC-HのQ6をCで計算し、指定した回数の平均時間と中央値を出力するベンチマークです。計算方法の違う2つの版があります。


```sql
CREATE TABLE lineitem (
    l_extendedprice DECIMAL(15, 2),
    l_discount      DECIMAL(15, 2),
    l_quantity      DECIMAL(15, 2),
    l_shipdate      DATE
);

SELECT
    SUM(l_extendedprice * l_discount) AS revenue
FROM lineitem
WHERE
    l_shipdate >= DATE '1994-01-01'
    AND l_shipdate < DATE '1995-01-01'
    AND l_discount BETWEEN 0.05 AND 0.07
    AND l_quantity < 24;
```

## 概要

| | OpenMP版 | DDOT版 |
|---|---|---|
| ディレクトリ | `tpch-q6-openmp` | `tpch-q6-ddot` |
| 計測プログラム | `q6_omp` | `q6_ddot` |
| 計算方法 | `parallel for reduction` のループ1つで、絞り込みと合計を行う | OpenMPで絞り込んだ配列を作り、内積をBLASの `cblas_ddot` で計算する |
| 追加のライブラリ | 不要 | OpenBLASなど、CBLASの使えるBLAS |

共通する点は次のとおりです。

- データ生成ツール `gen_lineitem` が入っていて、スケールファクタ（SF）を指定できます。
- データファイルの形式は同じで、一方で作ったファイルをもう一方でも使えます。
- 計測プログラムは、データをメモリに読み込んでから計算します。
- コンパイラはgcc、最適化オプションは `-O3`、時間計測は `clock_gettime(CLOCK_MONOTONIC)` です。

## 動作させる方法

必要なものは、Linux、gcc（OpenMP対応）、GNU makeです。

### OpenMP版

```sh
cd tpch-q6-openmp
make
make run SF=1 RUNS=20
```

### DDOT版

```sh
sudo apt install libopenblas-openmp-dev     # Ubuntu / Debian の場合
cd tpch-q6-ddot
make
make run SF=1 RUNS=20
```

`make run` は、データファイルがなければ `data/` に作ってから計測します。

### makeで指定できる値

| 変数 | 意味 | 既定値 |
|---|---|---|
| `SF` | スケールファクタ | 1 |
| `RUNS` | 計測する回数 | 10 |
| `THREADS` | スレッド数 | `OMP_NUM_THREADS`、なければ全CPU |
| `MODE` | DDOT版だけ。`pack` または `mask` | `pack` |

`make check` は、SF 0.01と0.1で答えが正しいかを確かめます。`make clean` はビルド結果を、`make distclean` は生成したデータも含めて消します。

### 直接実行する場合

```sh
./gen_lineitem -s 1 -o lineitem_sf1.bin
./q6_omp -r 20 -t 8 lineitem_sf1.bin             # OpenMP版
./q6_ddot -m pack -r 20 -t 8 lineitem_sf1.bin    # DDOT版
```

| 計測プログラムのオプション | 意味 | 既定値 |
|---|---|---|
| `-r RUNS` | 計測する回数 | 10 |
| `-w WARMUP` | 計測前に捨てる実行の回数 | 1 |
| `-t THREADS` | OpenMPのスレッド数 | `OMP_NUM_THREADS`、なければ全CPU |
| `-v` | 各回の時間も出力 | なし |
| `-m pack` / `-m mask` | DDOT版だけ。条件に合う行の渡し方 | `pack` |
| `-b BLAS_THREADS` | DDOT版だけ。DDOTの中のスレッド数（OpenBLASだけ） | `-t` と同じ |

`gen_lineitem` の `-s` には、0.001から10000までを0.001刻みで指定できます。

### 出力の例

OpenMP版をSF 0.01、5回で実行した例です。

```text
file       : data/lineitem_sf0.01.bin
scale      : 0.01
rows       : 60175
threads    : 4
load       : 1.220 ms (not included in the times below)
runs       : 5 (after 1 warm-up)
Q6 time    : mean 0.039410 ms, median 0.037465 ms, min 0.032089 ms, max 0.048496 ms
revenue    : 1193053.2253
check      : OK (exact answer from generator: 1193053.2253)
```

`mean` が平均、`median` が中央値です。DDOT版は、内訳として `filter`（絞り込み）と `ddot`（内積）の時間も出力します。

## 計測の範囲

- `date_ok` は、読み込み時に `l_shipdate` から作ります。**日付の比較とファイルの読み込みは、計測時間に含みません。**
- 最初の1回は捨てます。含めたいときは `-w 0` を付けてください。
- DDOT版の `Q6 time` は、絞り込みと内積の合計です。OpenMP版の `Q6 time` とそのまま比べられます。

## DDOT版の仕組み

DDOTは条件で行を選べないので、先にOpenMPで絞り込んだ配列を作ります。渡し方は2つあります。

- **`pack`（既定）:** 条件に合う行のpriceとdiscountを、連続した2つの配列に詰めます。DDOTは合った行（全体の約1.9%）だけを計算します。
- **`mask`:** 条件に合わない行のpriceを0にした、全行分の配列を作ります。DDOTは全行を計算します。

OpenBLASは、OpenMPを使うビルド（`libopenblas-openmp-dev`）をおすすめします。pthreadを使うビルドでは時間が大きくばらつきました。その場合は `-b 1` を付けると安定します。

## 速さの目安

4 vCPUの仮想マシン（Xeon 2.3GHz）、SF 10、4スレッドで、20回の計測を3度ずつ行ったときの中央値の範囲です。

| | Q6 time | filter | ddot |
|---|---|---|---|
| OpenMP版 | 65〜80 ms | - | - |
| DDOT版 `pack` | 64〜82 ms | 63〜81 ms | 0.3〜0.7 ms |
| DDOT版 `mask` | 117〜150 ms | 87〜107 ms | 30〜43 ms |

`pack` は時間のほとんどが絞り込みで、OpenMP版とほぼ同じ速さです。

## データと答えの確認

データファイルは、Q6で使う4列だけを列ごとに並べたバイナリです。1行28バイトで、SF 1なら約600万行、168MBです。値はTPC-Hの公式ツールdbgenと同じ乱数の方式で作ります。

| SF | 行数 | Q6の答え |
|---|---|---|
| 0.01 | 60,175 | 1193053.2253 |
| 0.1 | 600,572 | 11803420.2534 |
| 1 | 6,001,215 | 123141078.2283 |
| 10 | 59,986,052 | 1230113636.0101 |

どちらの版も、この4つのSFで、DuckDBが公開しているQ6の答えと小数4桁まで一致しました。計測プログラムは実行のたびに答えを確かめ、合わなければ `MISMATCH` と表示します。

## 注意点

- SF 10より大きいデータでは試していません。
- DDOT版の動作は、Ubuntu 24.04のOpenBLAS 0.3.26で確かめました。
- データ生成ツールはdbgenそのものではないので、結果はTPCの公式な測定値としては使えません。

ファイル形式やビルドの細かい設定は、それぞれのディレクトリ内のREADME.mdにあります。

## PGとの比較
- [PostgreSQLでのTPC-H Q6の計測（SF 10）](./PG_Q6.md)

## さらに直接計算コードをチューニングしてみた
- [コチラ](./OPTIMIZED_DEDICATED.md)
