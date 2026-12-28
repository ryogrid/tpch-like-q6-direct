#!/bin/bash
# テーブルを共有バッファに載せてから、Q6をウォームアップ後にRUNS回測る
#   ./2_bench.sh 出力フォルダ [max_parallel_workers_per_gather]
# TABLEとQUERYで、測るテーブルとSQLファイルを変えられる(既定はlineitemとq6.sql)
# PREPARED=1 とすると、最初に1回PREPAREし、各回はEXECUTEだけを実行して測る
# 2つ目を省くとPostgreSQLの既定値(2)で測る。時間はpsqlの\timing(クライアント側、CLOCK_MONOTONIC)
set -euo pipefail
cd "$(dirname "$0")"
OUT=$1; WORKERS=${2:-2}; RUNS=${RUNS:-20}; WARMUP=${WARMUP:-3}
TABLE=${TABLE:-lineitem}; QUERY=${QUERY:-q6.sql}; PREPARED=${PREPARED:-0}
PGDATA=${PGDATA:-/var/lib/postgresql/q6bench}
PSQL="psql -h /var/run/postgresql -p 5544 -v ON_ERROR_STOP=1 -X -U postgres tpch"
mkdir -p "$OUT"
lscpu | grep 'Model name' > "$OUT/cpu.txt"
export PGOPTIONS="-c max_parallel_workers_per_gather=$WORKERS"

snapshot() {   # 読み込みとチェックポイントの累計
    $PSQL -At -F ' ' <<S
SELECT 'checkpoints_timed', checkpoints_timed FROM pg_stat_bgwriter;
SELECT 'checkpoints_req', checkpoints_req FROM pg_stat_bgwriter;
SELECT 'last_checkpoint_lsn', checkpoint_lsn FROM pg_control_checkpoint();
SELECT 'table_blocks_read_from_disk_or_os', heap_blks_read FROM pg_statio_user_tables WHERE relname = '$TABLE';
SELECT 'table_blocks_hit_in_shared_buffers', heap_blks_hit FROM pg_statio_user_tables WHERE relname = '$TABLE';
SELECT 'temp_files', temp_files FROM pg_stat_database WHERE datname = 'tpch';
S
    awk '{r+=$6} END {print "os_disk_sectors_read", r}' /proc/diskstats
    awk '$1=="pswpin"||$1=="pswpout"' /proc/vmstat
}
cached() {
    $PSQL -c "SELECT c.relpages AS table_pages, count(b.*) AS pages_in_shared_buffers,
              count(*) FILTER (WHERE b.isdirty) AS dirty,
              pg_size_pretty(pg_relation_size('$TABLE')) AS table_size
              FROM pg_class c LEFT JOIN pg_buffercache b
              ON b.relfilenode = pg_relation_filenode(c.oid) AND b.relforknumber = 0
             AND b.reldatabase = (SELECT oid FROM pg_database WHERE datname = current_database())
              WHERE c.relname = '$TABLE' GROUP BY c.relpages"
}

$PSQL -c "SELECT pg_prewarm('$TABLE') AS prewarmed_pages" > "$OUT/shared_buffers.txt"
echo '--- before' >> "$OUT/shared_buffers.txt"; cached >> "$OUT/shared_buffers.txt"
$PSQL -c "SELECT version()" -c "SELECT name, setting, unit, source FROM pg_settings
   WHERE source NOT IN ('default','override') OR name IN ('max_parallel_workers','jit','max_worker_processes','fsync','huge_pages')
   ORDER BY name" > "$OUT/settings.txt"

# ウォームアップと計測は同じ接続で続けて行う
run_sql() { if [ "$PREPARED" = 1 ]; then echo 'EXECUTE q6;'; else cat "$QUERY"; fi; }
{
    if [ "$PREPARED" = 1 ]; then echo "PREPARE q6 AS $(cat "$QUERY")"; fi    # 計測に含めない
    echo '\timing on'
    for ((i = 0; i < WARMUP + RUNS; i++)); do run_sql; done
    echo '\timing off'
    if [ "$PREPARED" = 1 ]; then
        # 同じ接続のまま、計画が使い回されたかと、実行計画を確かめる
        echo "\\o $OUT/prepared_statement.txt"
        echo '\pset tuples_only off'
        echo '\pset format aligned'
        echo 'SELECT name, generic_plans, custom_plans, statement FROM pg_prepared_statements;'
        echo "\\o $OUT/explain.txt"
        echo '\pset tuples_only on'
        echo '\pset format unaligned'
        echo 'EXPLAIN (ANALYZE, BUFFERS, VERBOSE, SETTINGS) EXECUTE q6;'
    fi
} > "$OUT/.runs.sql"
snapshot > "$OUT/.before"
date -u +'start %FT%TZ' > "$OUT/runs_raw.txt"
$PSQL -At < "$OUT/.runs.sql" >> "$OUT/runs_raw.txt"
date -u +'end %FT%TZ' >> "$OUT/runs_raw.txt"
sleep 1
snapshot > "$OUT/.after"
paste -d' ' "$OUT/.before" "$OUT/.after" | awk 'BEGIN{printf "%-36s %14s %14s\n", "item", "before", "after"} {printf "%-36s %14s %14s\n", $1,$2,$4}' > "$OUT/counters_before_after.txt"
echo '--- after' >> "$OUT/shared_buffers.txt"; cached >> "$OUT/shared_buffers.txt"
# 実行計画は時間の計測とは別に、あとで1回とる
[ "$PREPARED" = 1 ] || $PSQL -At -c "EXPLAIN (ANALYZE, BUFFERS, VERBOSE, SETTINGS) $(cat $QUERY)" > "$OUT/explain.txt"
grep -h checkpoint "$PGDATA/server.log" > "$OUT/checkpoint_log.txt" || true
rm -f "$OUT"/.runs.sql "$OUT"/.before "$OUT"/.after

awk -v w="$WARMUP" -v out="$OUT/times.csv" '
  /^[0-9.]+$/ { ans[$1]++ }
  /^Time:/ { n++; if (n > w) { t[n-w] = $2 } else warm = warm " " $2 }
  END {
    m = n - w; print "run,ms" > out
    for (i = 1; i <= m; i++) { print i "," t[i] > out; s += t[i]; a[i] = t[i] + 0 }
    for (i = 2; i <= m; i++) { v = a[i]; for (j = i-1; j > 0 && a[j] > v; j--) a[j+1] = a[j]; a[j+1] = v }
    med = m % 2 ? a[(m+1)/2] : (a[m/2] + a[m/2+1]) / 2
    for (k in ans) printf "answer   : %s (%d times), rounded %.4f\n", k, ans[k], k
    printf "warm-up  :%s ms (excluded)\nruns     : %d\nmean     : %.3f ms\nmedian   : %.3f ms\nmin      : %.3f ms\nmax      : %.3f ms\n", warm, m, s/m, med, a[1], a[m]
  }' "$OUT/runs_raw.txt" | tee "$OUT/summary.txt"
