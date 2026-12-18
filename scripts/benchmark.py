"""Reproducible in-process measurements. Import timings are stored separately."""
import argparse
import csv
import json
import os
import platform
import random
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import duckdb
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import psutil

from common import binary, create, output_dir, query
from generate import generate

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests/differential"))
from compare import check

GROUP = ("SELECT detector_id, COUNT(*) AS n, AVG(energy) AS mean_energy "
         "FROM events GROUP BY detector_id ORDER BY detector_id")
RANGE = "SELECT COUNT(*) AS n FROM {} WHERE M BETWEEN 90 AND 92"
JOIN = ("SELECT d.name, COUNT(*) AS n FROM small AS e JOIN detectors AS d "
        "ON e.detector_id=d.id GROUP BY d.name ORDER BY d.name")
SCHEMA = "id BIGINT, detector_id BIGINT, M DOUBLE, energy DOUBLE, px DOUBLE, py DOUBLE, pz DOUBLE, weight DOUBLE"


def write_csv(path, items):
    with path.open("w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, list(items[0]))
        writer.writeheader()
        writer.writerows(items)


def describe(exe, args, threads):
    build = exe.parent
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    if "CMAKE_BUILD_TYPE:STRING=Release" not in cache:
        raise RuntimeError("A Release build is required")
    commands = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
    command = next(c["command"] for c in commands if c["file"].endswith("database.cpp"))
    compiler = next(line.split("=", 1)[1] for line in cache.splitlines()
                    if line.startswith("CMAKE_CXX_COMPILER:"))
    version = subprocess.check_output([compiler, "--version"], text=True).splitlines()[0]
    commit = None
    if shutil.which("git"):
        p = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True, capture_output=True)
        if not p.returncode:
            commit = p.stdout.strip()
    cpu = platform.processor()
    if Path("/proc/cpuinfo").exists():
        cpu = next((x.split(":", 1)[1].strip() for x in Path("/proc/cpuinfo").read_text().splitlines()
                    if x.startswith("model name")), cpu)
    return dict(cpu=cpu, logical_cpus=os.cpu_count(), ram=psutil.virtual_memory().total,
                os=platform.platform(), wsl="microsoft" in platform.release().lower(),
                compiler=version, compile_command=command.replace(str(ROOT), ".").replace(ROOT.as_posix(), "."),
                commit=commit, duckdb=duckdb.__version__, python=platform.python_version(),
                numpy=np.__version__, seed=args.seed, rows=args.rows, threads=threads, repeats=args.repeats,
                warmup=2, cache="OS cache uncontrolled", join_rows=min(args.rows, 2048),
                timing="SQL to materialized result. C++ Database vs Python DuckDB fetchall. Imports separate.")


def configurations(threads):
    cases = []

    def add(label, sql, p=1, block=8192, batch=1024, mode="auto", prune=True, duck=False):
        cases.append(dict(label=label, sql=sql, threads=p, block_rows=block, batch_rows=batch,
                          join=mode, pruning=prune, duck=duck))

    for n in threads:
        add(f"group-{n}", GROUP, p=n, duck=True)
    for table in ("events", "sorted_events"):
        for pruning in (True, False):
            add(f"{table}-{'prune' if pruning else 'full'}", RANGE.format(table), prune=pruning, duck=pruning)
    for mode in ("nested", "hash"):
        add(f"join-{mode}", JOIN, mode=mode, duck=mode == "hash")
    for block in (1024, 8192, 65536):
        add(f"block-{block}", GROUP, block=block)
    for batch in (128, 1024, 4096):
        add(f"batch-{batch}", GROUP, batch=batch)
    return cases


def measure(case, exe, con, db, out, repeats, rng):
    flags = ["--threads", str(case["threads"]), "--join", case["join"], "--batch-rows", str(case["batch_rows"])]
    if not case["pruning"]:
        flags.append("--no-pruning")
    sql = case["sql"]
    path = out / (case["label"] + ".sql")
    path.write_text(sql, encoding="utf-8")
    con.execute(f"SET threads={case['threads']}")
    reference = con.execute(sql).fetchall()
    actual = query(exe, db, sql, *flags, timeout=300)
    check(actual["rows"], reference, True)
    plan = query(exe, db, "EXPLAIN ANALYZE " + sql, *flags, timeout=300)["plan"]
    scans = [n for n in plan["nodes"] if n["name"] == "Scan"]
    metadata = dict(partitions=plan["partitions"], workers=plan["workers"],
                    bytes_read=sum(n["bytes_read"] for n in scans),
                    skipped=sum(n["blocks_skipped"] for n in scans),
                    blocks=sum(n["blocks_total"] for n in scans))
    if plan["nodes"][plan["root"]]["rows_out"] != len(reference):
        raise AssertionError("Profile row mismatch")
    if not case["pruning"] and metadata["skipped"]:
        raise AssertionError("Pruning was disabled")
    engines = ["ParticleDB", "DuckDB"] if case["duck"] else ["ParticleDB"]
    rng.shuffle(engines)
    for engine in engines:
        if engine == "ParticleDB":
            runner = binary(exe.with_name("pdb_query_bench"))
            cmd = [runner, "--db", db, "--file", path, "--warmup", "2", "--repeats", str(repeats), *flags]
            proc = subprocess.run(cmd, capture_output=True, encoding="utf-8", timeout=1800)
            if proc.returncode:
                raise RuntimeError(proc.stderr)
            result = json.loads(proc.stdout)
            if result["rows"] != len(reference):
                raise AssertionError(result)
            samples = result["times_ns"]
        else:
            samples = []
            for i in range(2+repeats):
                start = time.perf_counter_ns()
                result = con.execute(sql).fetchall()
                ns = time.perf_counter_ns()-start
                check(result, reference, True)
                if i >= 2:
                    samples.append(ns)
        if len(samples) != repeats or min(samples) <= 0:
            raise AssertionError("Invalid timing samples")
        row = dict(case, engine=engine, output_rows=len(reference))
        row.pop("duck")
        if engine == "DuckDB":
            row.update(block_rows="", batch_rows="", join="", pruning="")
            row.update({k: "" for k in metadata})
        else:
            row.update(metadata)
        yield row, samples


def measure_imports(exe, folder, args, out):
    """Repeat imports into fresh databases outside the query timing loop."""
    rng = random.Random(args.seed)
    samples = []
    path = folder / "events.csv"
    source = str(path).replace("'", "''")
    engines = ["ParticleDB CLI", "DuckDB Python"]
    for attempt in range(args.repeats + 2):
        rng.shuffle(engines)
        for engine in engines:
            with tempfile.TemporaryDirectory(dir=folder) as fresh:
                db = Path(fresh) / "store"
                start = time.perf_counter_ns()
                if engine == "ParticleDB CLI":
                    count = create(exe, db, "events", path)
                else:
                    with duckdb.connect(str(db)) as reference:
                        reference.execute("SET threads=1")
                        reference.execute(f"CREATE TABLE events ({SCHEMA})")
                        reference.execute(f"COPY events FROM '{source}' (FORMAT csv, HEADER true)")
                        count = reference.execute("SELECT COUNT(*) FROM events").fetchone()[0]
                elapsed = time.perf_counter_ns() - start
                if count != args.rows:
                    raise AssertionError("Import count mismatch")
                if attempt >= 2:
                    samples.append(dict(engine=engine, rows=count, repetition=attempt-1, ns=elapsed))
    write_csv(out / "import_raw.csv", samples)
    summary = []
    for engine in engines:
        times = [s["ns"] for s in samples if s["engine"] == engine]
        q1, q3 = np.percentile(times, [25, 75])
        summary.append(dict(engine=engine, rows=args.rows, median_ns=statistics.median(times), iqr_ns=q3-q1))
    write_csv(out / "import_summary.csv", summary)


def prepare(exe, con, tmp, args, out, rng):
    generate(tmp, args.rows, args.seed)
    measure_imports(exe, tmp, args, out)
    con.execute("SET threads=1")
    imports = []
    for block in (1024, 8192, 65536):
        db = tmp / str(block)
        for name in (["events", "detectors", "small", "sorted_events"] if block == 8192 else ["events"]):
            path = tmp / (name + ".csv")
            expected = {"detectors": 256, "small": min(args.rows, 2048)}.get(name, args.rows)
            engines = ["ParticleDB CLI", "DuckDB Python"] if block == 8192 else ["ParticleDB CLI"]
            rng.shuffle(engines)
            for engine in engines:
                if engine.startswith("Particle"):
                    start = time.perf_counter_ns()
                    n = create(exe, db, name, path, block)
                    duration = time.perf_counter_ns()-start
                else:
                    schema = "id BIGINT, name VARCHAR" if name == "detectors" else SCHEMA
                    source = str(path).replace("'", "''")
                    start = time.perf_counter_ns()
                    con.execute(f"CREATE TABLE {name} ({schema})")
                    con.execute(f"COPY {name} FROM '{source}' (FORMAT csv, HEADER true)")
                    duration = time.perf_counter_ns()-start
                    n = con.execute(f"SELECT COUNT(*) FROM {name}").fetchone()[0]
                if n != expected:
                    raise AssertionError((name, n, expected))
                imports.append(dict(engine=engine, table=name, rows=n, ns=duration,
                                    block_rows=block if engine.startswith("Particle") else ""))
    write_csv(out / "imports.csv", imports)


def plots(summary, out):
    for name, prefixes in [("threads", ("group-",)), ("pruning", ("events-", "sorted_events-")),
                           ("join", ("join-",)), ("sizes", ("block-", "batch-"))]:
        rows = sorted([r for r in summary if r["label"].startswith(prefixes)],
                      key=lambda r: (r["threads"], r["label"], r["engine"]))
        fig, ax = plt.subplots(figsize=(9, 4.8), layout="constrained")
        y = np.arange(len(rows))
        ax.barh(y, [r["median_ns"]/1e6 for r in rows],
                color=["#006d77" if r["engine"] == "ParticleDB" else "#d17b24" for r in rows])
        ax.set_yticks(y, [r["engine"]+"  "+r["label"] for r in rows])
        ax.set(xlabel="Median elapsed time [ms]", title=f"Synthetic data • {name} • OS cache uncontrolled")
        ax.invert_yaxis()
        fig.savefig(out / f"{name}.png", dpi=140)
        plt.close(fig)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    parser.add_argument("--rows", type=int, default=100000)
    parser.add_argument("--threads", default="1,2,4,8")
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--repeats", type=int, default=7)
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    threads = sorted({1, *map(int, args.threads.split(","))})
    if args.repeats < 7 or not 1 <= min(threads) <= max(threads) <= 256:
        parser.error("Use at least 7 repeats and 1-256 threads")
    exe = binary(args.bin)
    out = output_dir(args.out)
    rng = random.Random(args.seed)
    configs = configurations(threads)
    rng.shuffle(configs)
    env = describe(exe, args, threads)
    env["configurations"] = configs
    (out / "environment.json").write_text(json.dumps(env, indent=2), encoding="utf-8")
    raw, summary = [], []
    with tempfile.TemporaryDirectory(dir=out) as folder:
        tmp = Path(folder)
        with duckdb.connect(str(tmp / "reference.duckdb")) as con:
            prepare(exe, con, tmp, args, out, rng)
            for case in configs:
                db = tmp / str(case["block_rows"])
                for row, samples in measure(case, exe, con, db, out, args.repeats, rng):
                    for i, ns in enumerate(samples):
                        raw.append(dict(row, repetition=i+1, ns=ns))
                    q1, q3 = np.percentile(samples, [25, 75])
                    summary.append(dict(row, median_ns=statistics.median(samples), iqr_ns=q3-q1,
                                        speedup="", efficiency=""))
                    print(row["label"], row["engine"], summary[-1]["median_ns"], flush=True)
    for r in summary:
        if r["label"].startswith("group-"):
            base = next(x["median_ns"] for x in summary if x["engine"] == r["engine"] and x["label"] == "group-1")
            r["speedup"] = base / r["median_ns"]
            r["efficiency"] = r["speedup"] / r["threads"]
    write_csv(out / "raw.csv", raw)
    write_csv(out / "summary.csv", summary)
    plots(summary, out)
    print("PASS experiments 2-6. Run pdb_bench separately for layout experiment 1.")


if __name__ == "__main__":
    main()
