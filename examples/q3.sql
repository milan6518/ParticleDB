SELECT COUNT(*) AS n, SUM(energy) AS s, MIN(M) AS lo, AVG(M) AS a
FROM events WHERE M > 200;
