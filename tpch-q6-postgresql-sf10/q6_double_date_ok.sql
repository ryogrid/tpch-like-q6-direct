SELECT SUM(l_extendedprice * l_discount) AS revenue FROM lineitem_double WHERE date_ok AND l_discount BETWEEN 0.05 AND 0.07 AND l_quantity < 24;
