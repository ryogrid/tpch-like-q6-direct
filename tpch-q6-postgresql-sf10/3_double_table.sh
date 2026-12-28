#!/bin/bash
# 1_setup.shで作ったlineitem(numeric)から、double precisionとdate_okのテーブルlineitem_doubleを作る
set -euo pipefail
cd "$(dirname "$0")"
PSQL="psql -h /var/run/postgresql -p 5544 -v ON_ERROR_STOP=1 -X -U postgres tpch"
time $PSQL -f schema_double_date_ok.sql
time $PSQL -c 'VACUUM (FREEZE, ANALYZE) lineitem_double' -c 'CHECKPOINT'
