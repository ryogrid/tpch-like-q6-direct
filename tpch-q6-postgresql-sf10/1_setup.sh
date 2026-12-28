#!/bin/bash
# 専用のデータベースクラスタを新しく作って起動し、SF10のlineitemを読み込む。rootで実行する
# NCOLS=4 (既定) はQ6が参照する4列だけ、NCOLS=16 は全列
# 必要なもの: postgresql-16 (Ubuntu 24.04)、tpchgen-cli 4.0.0 (PyPI)
set -euo pipefail
cd "$(dirname "$0")"
SF=${SF:-10}
NCOLS=${NCOLS:-4}
PGDATA=${PGDATA:-/var/lib/postgresql/q6bench}
BIN=/usr/lib/postgresql/16/bin
TPCHGEN=${TPCHGEN:-tpchgen-cli}
PSQL="runuser -u postgres -- psql -h /var/run/postgresql -p 5544 -v ON_ERROR_STOP=1 -X"
cd_conf=$(pwd)
# CSVの5,6,7,11列目が l_quantity, l_extendedprice, l_discount, l_shipdate
pick() { if [ "$NCOLS" = 4 ]; then cut -d, -f5,6,7,11; else cat; fi; }
[ -e "$PGDATA" ] && { echo "$PGDATA already exists"; exit 1; }
mkdir -p /var/run/postgresql && chown postgres:postgres /var/run/postgresql
cd /
runuser -u postgres -- $BIN/initdb -D "$PGDATA" --locale=C.UTF-8 -E UTF8 >/dev/null
cat "$cd_conf/bench.conf" >> "$PGDATA/postgresql.conf"
runuser -u postgres -- $BIN/pg_ctl -w -D "$PGDATA" -l "$PGDATA/server.log" start
$PSQL -c 'CREATE DATABASE tpch' postgres
$PSQL -f - tpch < "$cd_conf/schema_${NCOLS}columns.sql"
time "$TPCHGEN" csv -s "$SF" --tables=lineitem --stdout | pick | $PSQL -c "COPY lineitem FROM STDIN WITH (FORMAT csv, HEADER true)" tpch
$PSQL -c 'CREATE EXTENSION pg_prewarm' -c 'CREATE EXTENSION pg_buffercache' tpch
time $PSQL -c 'VACUUM (FREEZE, ANALYZE) lineitem' -c 'CHECKPOINT' tpch
