"""Synthetic events for storage experiments. No physics model is implied."""
import argparse
import csv
import shutil
from pathlib import Path

import numpy as np
import psutil
from common import output_dir

HEADER = "id,detector_id,M,energy,px,py,pz,weight"
FORMATS = ["%d", "%d"] + ["%.8f"] * 6
CHUNK = 50000


def estimate(rows, folder):
    if not 1 <= rows <= 100000000:
        raise ValueError("Expected 1 to 100000000 rows")
    disk = rows * 750 + 128 * 2**20
    memory = rows * 170 + 512 * 2**20
    print(f"Estimated free space needed: {disk/2**20:.1f} MiB disk, {memory/2**20:.1f} MiB RAM",
          flush=True)
    if disk > shutil.disk_usage(folder).free or memory > psutil.virtual_memory().available:
        raise RuntimeError("Insufficient estimated resources for this run")


def generate(folder, rows, seed):
    estimate(rows, folder)
    rng = np.random.default_rng(seed)
    with (folder / "detectors.csv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(["id", "name"])
        writer.writerows((i, f"station_{i:03d}") for i in range(256))
    values = np.empty((rows, 8), dtype=np.float64)
    for start in range(0, rows, CHUNK):
        a = values[start:start+CHUNK]
        size = len(a)
        a[:, 0] = np.arange(start+1, start+size+1)
        a[:, 1] = rng.integers(0, 256, size)
        a[:, 2] = rng.integers(200000000, 11000000000, size) / 1e8
        a[:, 3] = rng.uniform(0, 500, size)
        a[:, 4:] = rng.normal(size=(size, 4))

    def save(name, count, order=None):
        with (folder / f"{name}.csv").open("w", encoding="ascii", newline="") as stream:
            stream.write(HEADER + "\n")
            for start in range(0, count, CHUNK):
                sl = slice(start, min(start+CHUNK, count))
                np.savetxt(stream, values[sl if order is None else order[sl]], fmt=FORMATS, delimiter=",")

    save("events", rows)
    save("small", min(2048, rows))
    save("sorted_events", rows, np.argsort(values[:, 2], kind="stable"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--rows", type=int, default=100000)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    generate(output_dir(args.out), args.rows, args.seed)
