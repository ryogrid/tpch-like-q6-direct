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
