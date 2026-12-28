-- TPC-Hのlineitemのうち、Q6が参照する4列だけ。型はTPC-Hに合わせる。索引と主キーは付けない
CREATE TABLE lineitem (
    l_quantity      numeric(15,2) NOT NULL,
    l_extendedprice numeric(15,2) NOT NULL,
    l_discount      numeric(15,2) NOT NULL,
    l_shipdate      date          NOT NULL
);
