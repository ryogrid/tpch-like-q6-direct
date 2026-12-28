# PostgreSQLでのTPC-H Q6の計測（SF 10）

計測日: 2026年12月28日（日本時間）

## 要約

最終の測定は、OpenMP版と条件を揃えたテーブル（数値は `double precision`、日付の代わりに真理値の `date_ok`）に、prepared statementで実行したものです。ウォームアップ3回を除く20回の結果で、答えは小数4桁に丸めると、毎回、公開されている値 1230113636.0101 と一致しました。

| 最終の測定 | 平均 | 中央値 |
|---|---|---|
| PostgreSQL、既定の並列度（3プロセス） | 740.778 ms | 733.019 ms |
| PostgreSQL、4プロセス | 612.310 ms | 616.159 ms |
| 比較: OpenMP版、4スレッド | 62.557 ms | 62.467 ms |

測定中にチェックポイントは走らず、ディスクからの読み込みもありませんでした。条件と詳しい結果は6章にあります。

1章から5章は、先に行った1回目の測定（`numeric` 型と `l_shipdate` のテーブル、prepared statementなし）の記録です。**1回目と最終の測定では、仮想マシンのCPUが違います**（2.10GHzと2.30GHz）。同じCPUで測り直した比較は6章にあります。

### 1回目の測定の要約

ウォームアップ3回を除く20回の結果です。答えは毎回、公開されている値 1230113636.0101 と一致しました。

| | 平均 | 中央値 |
|---|---|---|
| PostgreSQL、既定の並列度（3プロセス） | 1248.758 ms | 1242.257 ms |
| PostgreSQL、4プロセス | 1045.156 ms | 1034.475 ms |
| 比較: OpenMP版、4スレッド | 73.437 ms | 73.405 ms |

測定中にチェックポイントは走らず、ディスクからの読み込みもありませんでした。

## 1. 測定環境（1回目）

| 項目 | 内容 |
|---|---|
| マシン | クラウドの仮想マシン |
| CPU | Intel Xeon 2.10GHz、4 vCPU |
| メモリ | 16GB、スワップなし |
| OS | Ubuntu 24.04 |
| PostgreSQL | 16.16（Ubuntuのパッケージ 16.16-0ubuntu0.24.04.1） |
| データ生成 | tpchgen-cli 4.0.0（PyPI） |

## 2. 測定条件（1回目: numeric版）

### データとテーブル

- スケールファクタは10で、lineitemは59,986,052行です。ほかのテーブルは作っていません。
- OpenMP版と条件を揃えるため、Q6が参照する4列だけを定義し、ロードしました。テーブルの大きさは2985 MBです。
- 型はTPC-Hに合わせました。索引と主キーは付けていません。

```sql
-- TPC-Hのlineitemのうち、Q6が参照する4列だけ。型はTPC-Hに合わせる。索引と主キーは付けない
CREATE TABLE lineitem (
    l_quantity      numeric(15,2) NOT NULL,
    l_extendedprice numeric(15,2) NOT NULL,
    l_discount      numeric(15,2) NOT NULL,
    l_shipdate      date          NOT NULL
);
```

### クエリ

```sql
SELECT SUM(l_extendedprice * l_discount) AS revenue FROM lineitem WHERE l_shipdate >= DATE '1994-01-01' AND l_shipdate < DATE '1995-01-01' AND l_discount BETWEEN 0.05 AND 0.07 AND l_quantity < 24;
```

### PostgreSQLの設定

既定値から変えたのは次の設定だけです。JITは既定のまま有効です。

```ini
# postgresql.conf に追加する設定。ここにないものはPostgreSQL 16の既定値のまま
listen_addresses = ''
port = 5544

# lineitem全体が載る大きさ(4列で約3GB、全16列で約9GB)
shared_buffers = 10GB
work_mem = 10GB                      # 上限値。Q6はソートもハッシュも使わないので、実際には消費しない

# 測定中にチェックポイントを起こさない
checkpoint_timeout = 1d              # 設定できる最大値
max_wal_size = 100GB                 # WALの量をきっかけにしたチェックポイントも防ぐ
log_checkpoints = on

# 測定中に自動VACUUM / ANALYZEを走らせない(ロード後に手動で実行済み)
autovacuum = off
```

- **共有バッファ:** テーブル全体が載る大きさです。大きなテーブルの順次走査は、そのままでは共有バッファの一部しか使わないので、`pg_prewarm` で全ページを載せてから測りました。
- **work_mem:** テーブル全体より大きくしました。ただし、Q6はソートもハッシュも使わないので、時間には影響しません。
- **チェックポイント:** 時間とWALの量のどちらをきっかけにしても起きない設定です。ロード直後に手動で1回実行し、測定前に書き込みを済ませました。

### 並列度

2通りで測りました。

- **既定（3プロセス）:** `max_parallel_workers_per_gather = 2`。ワーカー2つとリーダー1つで処理します。
- **4プロセス:** `max_parallel_workers_per_gather = 3`。OpenMP版の4スレッドに揃えました。

### 時間の測り方

psqlの `\timing` で、クライアント側の経過時間を測りました。1つの接続でウォームアップ3回と計測20回を続けて実行しています。構文解析、計画、JITコンパイル、並列ワーカーの起動、結果の返却も時間に含みます。

## 3. 測定手順（1回目: numeric版）

1. 専用のデータベースを新しく作り、上の設定で起動する。
2. tpchgen-cliでSF 10のlineitemを作り、4列を取り出して `COPY` でロードする。
3. `VACUUM (FREEZE, ANALYZE)` と `CHECKPOINT` を実行する。
4. `pg_prewarm` でテーブルを共有バッファに載せ、`pg_buffercache` で全ページが載ったことを確かめる。
5. チェックポイントとディスク読み込みの累計を記録する。
6. Q6をウォームアップとして3回、続けて計測として20回実行する。
7. 累計をもう一度記録し、測定前と比べる。
8. 時間の計測とは別に、`EXPLAIN (ANALYZE, BUFFERS)` を1回とる。

同じ手順は、`tpch-q6-postgresql-sf10.zip` のスクリプトで再現できます。Ubuntu 24.04で、rootで実行します。

```sh
apt install postgresql-16
pip install tpchgen-cli==4.0.0
./1_setup.sh                              # 手順1から3
./2_bench.sh result_default_2workers      # 手順4から8、既定の並列度
./2_bench.sh result_3workers 3            # 手順4から8、4プロセス
```

## 4. 測定結果（1回目: numeric版）

| | 平均 | 中央値 | 最小 | 最大 |
|---|---|---|---|---|
| 既定の並列度（3プロセス） | 1248.758 ms | 1242.257 ms | 1224.059 ms | 1348.235 ms |
| 4プロセス | 1045.156 ms | 1034.475 ms | 955.348 ms | 1200.889 ms |

### 各回の時間（ms）

| 回 | 既定（3プロセス） | 4プロセス |
|---|---|---|
| 1 | 1242.629 | 994.063 |
| 2 | 1235.355 | 973.438 |
| 3 | 1257.521 | 1022.590 |
| 4 | 1224.959 | 1061.774 |
| 5 | 1245.258 | 1200.889 |
| 6 | 1239.217 | 1101.071 |
| 7 | 1234.073 | 1133.843 |
| 8 | 1228.614 | 1010.192 |
| 9 | 1229.529 | 1046.360 |
| 10 | 1348.235 | 975.125 |
| 11 | 1245.277 | 1167.237 |
| 12 | 1275.758 | 965.056 |
| 13 | 1248.175 | 998.924 |
| 14 | 1224.059 | 955.348 |
| 15 | 1242.488 | 971.045 |
| 16 | 1278.139 | 1088.177 |
| 17 | 1242.026 | 1077.616 |
| 18 | 1225.614 | 993.959 |
| 19 | 1277.026 | 1117.276 |
| 20 | 1231.198 | 1049.143 |

ウォームアップの3回は、既定の並列度が1348.269、1286.508、1287.852 ms、4プロセスが1041.260、1204.656、1033.062 msでした。

### 条件どおりに測れたことの確認

どちらの並列度でも、測定の前後で次のとおりでした。

| 確認したこと | 結果 | 調べ方 |
|---|---|---|
| チェックポイント | 0回 | `pg_stat_bgwriter` の回数、最後のチェックポイントのLSN、サーバーログ |
| 共有バッファに載っていたページ | 382,128ページすべて（測定の前も後も） | `pg_buffercache` |
| 共有バッファの外から読んだブロック | 0 | `pg_statio_user_tables` |
| OSのディスク読み込みとスワップ | 0 | `/proc/diskstats`、`/proc/vmstat` |
| 一時ファイル | 0個 | `pg_stat_database` |

### 実行計画

どちらも並列の順次走査です。既定の並列度での要点は次のとおりです。

```
Finalize Aggregate
  Buffers: shared hit=382128
  ->  Gather
        Workers Planned: 2
        Workers Launched: 2
        ->  Partial Aggregate
              ->  Parallel Seq Scan on lineitem
                    Filter: l_shipdate, l_discount, l_quantity の条件
                    Buffers: shared hit=382128
```

JITコンパイルは、1プロセスあたり約0.1秒でした。

## 5. OpenMP版との比較（1回目: numeric版）

OpenMP版とDDOT版は、同じマシンでPostgreSQLの計測の直後に、SF 10、4スレッドで20回ずつ測り直しました。

| | 平均 | 中央値 |
|---|---|---|
| PostgreSQL、4プロセス | 1045.156 ms | 1034.475 ms |
| OpenMP版、4スレッド | 73.437 ms | 73.405 ms |
| DDOT版（pack）、4スレッド | 65.018 ms | 62.126 ms |

中央値では、OpenMP版はPostgreSQLの約14倍の速さです。ただし、次の違いが残っています。

- **日付の比較:** PostgreSQLは毎回 `l_shipdate` を比較します。OpenMP版とDDOT版は読み込み時に判定を済ませ、時間に含めていません。
- **数値の型:** PostgreSQLは `numeric` の10進演算、OpenMP版とDDOT版は `double` です。
- **データの並び:** PostgreSQLは行ごとの格納で、行ヘッダも読みます。OpenMP版とDDOT版は列ごとの配列です。
- **SQLの処理:** PostgreSQLの時間には、計画やJITコンパイルなども含みます。

それぞれが時間にどれだけ影響したかは、分けて測っていません。

## 6. 最終の測定: double precision、date_ok、prepared statement

OpenMP版と条件を揃えるため、テーブルの型と列、クエリの実行方法を変えて測り直しました。

### 1回目から変えた条件

| | 1回目 | 最終 |
|---|---|---|
| 数値の3列 | `numeric(15,2)` | `double precision` |
| 日付 | `l_shipdate`（date） | `date_ok`（boolean） |
| 日付の比較 | 毎回の計測に含む | テーブル作成時に済ませ、計測に含まない |
| 実行方法 | SQL文を毎回送る | prepared statement |
| テーブルの大きさ | 2985 MB | 3446 MB |
| CPU | Xeon 2.10GHz | Xeon 2.30GHz |

PostgreSQLの設定、バージョン、4 vCPU、メモリ16GB、並列度の2通り、ウォームアップ3回と計測20回は、1回目と同じです。

### テーブル

1回目の `lineitem` から作りました。列は4つで、索引と主キーは付けていません。

```sql
-- OpenMP版と条件を揃えたテーブル。数値はdouble precision、日付の代わりに真理値のdate_okを持つ
CREATE TABLE lineitem_double (
    l_quantity      double precision NOT NULL,
    l_extendedprice double precision NOT NULL,
    l_discount      double precision NOT NULL,
    date_ok         boolean          NOT NULL
);

-- 日付の比較はここで済ませる(計測に含めない)
INSERT INTO lineitem_double
SELECT l_quantity, l_extendedprice, l_discount,
       l_shipdate >= DATE '1994-01-01' AND l_shipdate < DATE '1995-01-01'
FROM lineitem;
```

### クエリ

最初に1回だけ `PREPARE` し、ウォームアップと計測では `EXECUTE` だけを繰り返しました。

```sql
PREPARE q6 AS
SELECT SUM(l_extendedprice * l_discount) AS revenue FROM lineitem_double WHERE date_ok AND l_discount BETWEEN 0.05 AND 0.07 AND l_quantity < 24;

EXECUTE q6;
```

- **計測に含むもの:** `EXECUTE q6` をpsqlから送り、結果が返るまでの時間です。並列ワーカーの起動とJITコンパイルを含みます。
- **計測に含まないもの:** `PREPARE` の時間と、`date_ok` を作る時間です。

### 手順

3章の手順1から3のあとに、次を行いました。

1. `lineitem` から `lineitem_double` を作り、`VACUUM (FREEZE, ANALYZE)` と `CHECKPOINT` を実行する。
2. `pg_prewarm` でテーブルを共有バッファに載せ、`pg_buffercache` で確かめる。
3. チェックポイントとディスク読み込みの累計を記録する。
4. 1つの接続で `PREPARE` し、`EXECUTE` をウォームアップ3回、計測20回と続けて実行する。
5. 同じ接続で `pg_prepared_statements` と `EXPLAIN (ANALYZE, BUFFERS) EXECUTE q6` を調べる。
6. 累計をもう一度記録し、測定前と比べる。

```sh
./1_setup.sh          # まだ実行していない場合
./3_double_table.sh
export TABLE=lineitem_double QUERY=q6_double_date_ok.sql PREPARED=1
./2_bench.sh final_prepared/round1/default_2workers
./2_bench.sh final_prepared/round1/3workers 3
```

### 結果

| | 平均 | 中央値 | 最小 | 最大 |
|---|---|---|---|---|
| 既定の並列度（3プロセス） | 740.778 ms | 733.019 ms | 619.711 ms | 874.161 ms |
| 4プロセス | 612.310 ms | 616.159 ms | 497.279 ms | 805.473 ms |

| 回 | 既定（3プロセス）ms | 4プロセス ms |
|---|---|---|
| 1 | 861.078 | 611.487 |
| 2 | 628.655 | 768.534 |
| 3 | 714.837 | 793.182 |
| 4 | 784.749 | 803.221 |
| 5 | 627.268 | 681.488 |
| 6 | 707.808 | 675.657 |
| 7 | 619.711 | 709.712 |
| 8 | 621.527 | 500.099 |
| 9 | 850.466 | 511.159 |
| 10 | 851.921 | 501.071 |
| 11 | 632.987 | 621.321 |
| 12 | 668.845 | 507.122 |
| 13 | 658.080 | 506.677 |
| 14 | 761.991 | 500.758 |
| 15 | 751.200 | 507.515 |
| 16 | 854.306 | 497.279 |
| 17 | 873.314 | 620.830 |
| 18 | 874.161 | 805.473 |
| 19 | 649.523 | 499.206 |
| 20 | 823.137 | 624.400 |

ウォームアップの3回は、既定の並列度が748.113、649.279、643.561 ms、4プロセスが643.440、656.195、624.538 msでした。

### 条件どおりに測れたことの確認

| 確認したこと | 結果（どちらの並列度も同じ） |
|---|---|
| チェックポイント | 0回 |
| 共有バッファに載っていたページ | 441,074ページすべて（測定の前も後も） |
| 共有バッファの外から読んだブロック | 0 |
| OSのディスク読み込みとスワップ | 0 |
| 一時ファイル | 0個 |
| 実行計画の使い回し | 23回とも同じ汎用プラン（`generic_plans` = 23、`custom_plans` = 0） |
| 並列実行 | 既定は計画2、起動2。4プロセスは計画3、起動3（計測直後に同じ接続で確認） |

JITコンパイルの結果は、prepared statementでも使い回されず、実行のたびに作り直されます。1プロセスあたり約0.07〜0.1秒でした。

### 答えと丸め

`double precision` の足し算は順番によって末尾の桁が変わり、並列実行では行を足す順番が毎回変わります。そのため、答えは 1230113636.0100942 から 1230113636.0101292 の間で少しずつ違いました。小数4桁に丸めると、すべて公開値の 1230113636.0101 と一致します。

### 結果のばらつき

仮想マシンの速さが時間によって変わったので、同じ測定をさらに2度行いました。最終の値は、先に決めておいた1度目のものです。

| 中央値（平均） | 1度目（最終） | 2度目 | 3度目 |
|---|---|---|---|
| 既定の並列度 | 733 (741) ms | 674 (754) ms | 639 (725) ms |
| 4プロセス | 616 (612) ms | 620 (639) ms | 602 (579) ms |
| OpenMP版、4スレッド | 62.5 (62.6) ms | 62.6 (62.7) ms | 64.3 (64.6) ms |
| DDOT版 `pack`、4スレッド | 69.0 (69.0) ms | 66.1 (66.1) ms | 69.4 (69.2) ms |

### OpenMP版との比較

| | 平均 | 中央値 |
|---|---|---|
| PostgreSQL、4プロセス | 612.310 ms | 616.159 ms |
| OpenMP版、4スレッド | 62.557 ms | 62.467 ms |
| DDOT版（pack）、4スレッド | 68.984 ms | 69.016 ms |

中央値では、OpenMP版はPostgreSQLの約10倍の速さです。数値の型、日付の扱い、列の数、並列度は揃いました。残っている違いは次のとおりです。

- **データの並び:** PostgreSQLは行ごとの格納で、1行ごとにヘッダを読みます。OpenMP版は列ごとの配列です。
- **実行の仕組み:** PostgreSQLは、行の取り出し、並列ワーカーの起動、JITコンパイルなどを毎回行います。

### 条件ごとの影響（同じCPUでの比較）

1回目と同じ `numeric` 版も、prepared statementを使わずに2.30GHzのCPUで測り直しました。それぞれ20回の計測を3度行ったときの、中央値の範囲です。

| prepared statementなし | 既定の並列度 | 4プロセス |
|---|---|---|
| `numeric` と `l_shipdate` | 1079〜1144 ms | 791〜914 ms |
| `double precision` と `date_ok` | 822〜853 ms | 653〜805 ms |

- **型と日付の列:** 既定の並列度では、`double precision` と `date_ok` にすると約4分の3の時間になりました。4プロセスではばらつきの範囲が一部重なりますが、短くなる傾向は同じです。
- **prepared statement:** 使った場合と使わない場合を交互に2組測ると、平均は704 msと712 ms、781 msと771 msで、差は見られませんでした（前が使わない場合）。省ける計画の時間が約0.2 msしかないためと考えられます。

各回の記録は、最終の測定が `final_prepared/`、prepared statementなしの測り直しが `rerun_unprepared/`、交互の比較が `check_prepared/` にあります。

## 付録: 全16列のテーブルの場合（1回目と同じマシン）

4列にする前に、lineitemの全16列（9023 MB）でも同じ手順で測りました。

| | 平均 | 中央値 |
|---|---|---|
| 既定の並列度（3プロセス） | 1918.498 ms | 1888.589 ms |
| 4プロセス | 1582.072 ms | 1548.421 ms |
