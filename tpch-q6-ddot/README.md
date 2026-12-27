# TPC-H Q6 ベンチマーク（内積をBLASのDDOTで計算する版）

TPC-HのQ6のうち、`price * discount` の合計をBLASのDDOT（`cblas_ddot`）で計算し、指定した回数の平均時間と中央値を出力します。データ生成ツールとファイル形式はOpenMP版（tpch-q6-openmp）と同じで、データファイルはどちらでも使えます。

## 使い方

必要なもの: Linux、gcc（OpenMP対応）、GNU make、CBLASの使えるBLAS（既定はOpenBLAS）。

```sh
sudo apt install libopenblas-openmp-dev     # Ubuntu / Debian の場合
make                                        # ビルド (gcc -O3 -fopenmp)
make check                                  # SF 0.01 と 0.1 で答えを確かめる
make run SF=1 RUNS=20                       # データがなければ作り、20回計測する
make run SF=1 RUNS=20 MODE=mask THREADS=8
```

直接実行する場合:

```sh
./gen_lineitem -s 1 -o lineitem_sf1.bin     # -s がスケールファクタ
./q6_ddot -m pack -r 20 -t 8 lineitem_sf1.bin
```

| q6_ddotのオプション | 意味 | 既定値 |
|---|---|---|
| `-m pack` / `-m mask` | 条件に合う行の渡し方（下で説明） | `pack` |
| `-r RUNS` | 計測する回数 | 10 |
| `-w WARMUP` | 計測前に捨てる実行の回数 | 1 |
| `-t THREADS` | OpenMPのスレッド数 | `OMP_NUM_THREADS`、なければ全CPU |
| `-b BLAS_THREADS` | DDOTの中のスレッド数（OpenBLASだけ） | `-t` と同じ |
| `-v` | 各回の時間も出力 | なし |

## 条件に合う行の渡し方

DDOTは条件で行を選べません。そこで、OpenMPで絞り込んだ配列を先に作り、それをDDOTに渡します。

| 方式 | filter（OpenMP） | ddot（BLAS） |
|---|---|---|
| `pack` | 条件に合う行のpriceとdiscountを、連続した2つの配列に詰める | 合った行だけの内積（全体の約1.9%） |
| `mask` | 条件に合わない行のpriceを0にした、全行分の配列を作る | 全行の内積 |

`pack` は、元のループと同じ行だけを掛け算するので既定にしました。`mask` は、DDOTに長い配列を渡したときの速さを見たい場合に向きます。

## 測っているもの

- **`Q6 time` は、絞り込み（filter）と内積（ddot）の合計です。** OpenMP版の `Q6 time` とそのまま比べられます。
- 内訳の `filter` と `ddot` も、それぞれ平均と中央値を出力します。
- 計測には `clock_gettime(CLOCK_MONOTONIC)` を使います。
- `date_ok[i]` は読み込み時に `l_shipdate` から作ります。日付の比較、読み込み、作業用配列の確保は計測に含みません。
- 最初の1回は捨てます。含めたいときは `-w 0` を付けてください。

## BLASとスレッド数

- `Makefile` はpkg-configでOpenBLASを探し、なければ `-lopenblas` を使います。ほかのBLASは次のように指定します。

  ```sh
  make BLAS_CFLAGS=-I/path/to/include BLAS_LIBS="-L/path/to/lib -lcblas -lblas"
  ```

- OpenBLASには、内部の並列化にOpenMPを使うビルドとpthreadを使うビルドがあります。**OpenMPのビルドをおすすめします。** pthreadのビルドでは、BLASのスレッドがOpenMPのスレッドとCPUを取り合い、時間が大きくばらつきました。
- pthreadのビルドを使うと、実行時に `note` を表示します。その場合は `-b 1` を付けると安定します。
- Ubuntu / Debianで両方が入っているときは、次のコマンドで切り替えます。

  ```sh
  sudo update-alternatives --config libopenblas.so.0-x86_64-linux-gnu
  ```

- 確認に使ったBLASは、Ubuntu 24.04のOpenBLAS 0.3.26（OpenMPとpthreadの両方）と、Reference BLAS 3.12.0です。

## 参考の計測値

4 vCPUの仮想マシン（Xeon 2.3GHz）、SF 10、4スレッド、OpenMPビルドのOpenBLASで、20回の計測を3度ずつ行ったときの中央値の範囲です。仮想マシンなので、回ごとのばらつきがあります。

| | Q6 time | filter | ddot |
|---|---|---|---|
| OpenMP版 | 65〜80 ms | - | - |
| DDOT版 `pack` | 64〜82 ms | 63〜81 ms | 0.3〜0.7 ms |
| DDOT版 `mask` | 117〜150 ms | 87〜107 ms | 30〜43 ms |

`pack` は時間のほとんどが絞り込みで、OpenMP版と同じくらいの速さです。`mask` は全行分の配列を書いてから読み直すので、その分だけ遅くなります。

## データファイル

Q6で使う4列だけを、列ごとに連続して並べたバイナリです。メモリ上の配列と同じ形なので、変換せずに複数スレッドで直接読み込みます。定義は `src/lineitem_file.h` にあります。

| 列 | 型 | 内容 |
|---|---|---|
| l_extendedprice | double | 数量 x 部品の価格 |
| l_discount | double | 0.00から0.10まで0.01刻み |
| l_quantity | double | 1から50の整数 |
| l_shipdate | int32 | 1970-01-01からの日数 |

1行28バイトで、SF 1なら約600万行、168MBです。メモリは1行25バイトに加えて、`mask` では作業用に1行8バイトを使います。`pack` の作業用配列は、条件に合った行の分だけ実際のメモリを使います。

公式ツールdbgenと同じ乱数の方式と初期値で値を作るので、dbgenのデータと同じ答えになります。

| SF | 行数 | Q6の答え |
|---|---|---|
| 0.01 | 60,175 | 1193053.2253 |
| 0.1 | 600,572 | 11803420.2534 |
| 1 | 6,001,215 | 123141078.2283 |
| 10 | 59,986,052 | 1230113636.0101 |

この4つは、DuckDBが公開しているQ6の答えと小数4桁まで一致します。SF 1はdbgenに付属する答え 123141078.23 とも一致します。

dbgenとの違い:

- Q6で使わない列とほかの表は作りません。テキスト形式（.tbl）も出力しません。
- 金額と割引率は、10進数ではなくdoubleで持ちます。割引率は `0.05` や `0.07` というリテラルと同じ値になるので、境界の行も正しく含まれます。
- SF 1.5のような1より大きい小数も指定できます。dbgenは小数点以下を切り捨てます。
- このツールはdbgenそのものではないので、結果はTPCの公式な測定値としては使えません。

`gen_lineitem` は、元の整数（セントとパーセント）から厳密な答えを求めてファイルに記録します。`q6_ddot` は計算結果をそれと比べ、合わなければ `MISMATCH` と表示して終了コード1を返します。
