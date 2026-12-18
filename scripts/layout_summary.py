"""Convert raw Google Benchmark repetitions to a small median and IQR table."""
import argparse
import csv
import json
import statistics
from collections import defaultdict
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("input", type=Path)
args = parser.parse_args()
data = json.loads(args.input.read_text(encoding="utf-8"))
groups = defaultdict(list)
for row in data["benchmarks"]:
    if row.get("run_type") == "iteration":
        assert row["time_unit"] == "ns" and not row.get("error_occurred")
        groups[row["name"]].append(row["real_time"])
if not groups or any(len(values) < 7 for values in groups.values()):
    raise ValueError("Run with --benchmark_repetitions=7 and keep raw samples")
with args.input.with_suffix(".csv").open("w", newline="", encoding="utf-8") as stream:
    writer = csv.writer(stream)
    writer.writerow(["case", "samples", "median_ns", "iqr_ns"])
    for name, values in groups.items():
        q1, _, q3 = statistics.quantiles(values, method="inclusive")
        writer.writerow([name, len(values), statistics.median(values), q3-q1])
