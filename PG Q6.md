# PostgreSQLでのTPC-H Q6の計測（SF 10）

計測日: 2026年12月28日（日本時間）

## 要約

ウォームアップ3回を除く20回の結果です。答えは毎回、公開されている値 1230113636.0101 と一致しました。

| | 平均 | 中央値 |
|---|---|---|
| PostgreSQL、既定の並列度（3プロセス） | 1248.758 ms | 1242.257 ms |
| PostgreSQL、4プロセス | 1045.156 ms | 1034.475 ms |
| 比較: OpenMP版、4スレッド | 73.437 ms | 73.405 ms |

測定中にチェックポイントは走らず、ディスクからの読み込みもありませんでした。

## 1. 測定環境

| 項目 | 内容 |
|---|---|
| マシン | クラウドの仮想マシン |
| CPU | Intel Xeon 2.10GHz、4 vCPU |
| メモリ | 16GB、スワップなし |
| OS | Ubuntu 24.04 |
| PostgreSQL | 16.16（Ubuntuのパッケージ 16.16-0ubuntu0.24.04.1） |
| データ生成 | tpchgen-cli 4.0.0（PyPI） |

## 2. 測定条件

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

## 3. 測定手順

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

## 4. 測定結果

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

## 5. OpenMP版との比較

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

## 付録: 全16列のテーブルの場合

4列にする前に、lineitemの全16列（9023 MB）でも同じ手順で測りました。

| | 平均 | 中央値 |
|---|---|---|
| 既定の並列度（3プロセス） | 1918.498 ms | 1888.589 ms |
| 4プロセス | 1582.072 ms | 1548.421 ms |
