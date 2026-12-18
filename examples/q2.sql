SELECT d.name AS detector, COUNT(*) AS n, AVG(e.energy) AS avg_energy
FROM events AS e INNER JOIN detectors AS d ON e.detector_id = d.id
WHERE e.M BETWEEN 90 AND 110
GROUP BY d.name ORDER BY n DESC, detector ASC;
