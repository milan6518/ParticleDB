"""Seeded, replayable differential testing against a typed DuckDB database."""
import argparse
import csv
import json
import platform
import random
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

import duckdb
from compare import check

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from common import binary, create, output_dir

SCHEMAS = {"events": "id BIGINT, k BIGINT, x DOUBLE, y BIGINT, tag VARCHAR",
           "labels": "uid BIGINT, k BIGINT, title VARCHAR"}
TEXTS = ["O'Brien", "abc", "A", "a,b", "beta", "Šuma", 'a"b', "a\nb", None]


def dataset(rng):
    def key():
        return rng.choice([None, -1, 0, 1, 2, 2, 3, 4])

    return {
        "events": [[1, 2, -1.5, -5, TEXTS[0]], [2, None, None, None, None], [3, 2, 0.0, 0, "A"]]
        + [[i, key(), rng.choice([None, rng.randint(-40, 40) / 4]), key(), rng.choice(TEXTS)]
           for i in range(4, rng.randint(18, 38))],
        "labels": [[1, 2, "first"], [2, 2, "second"], [3, None, None]]
        + [[i, key(), rng.choice(TEXTS)] for i in range(4, 13)],
    }


def load(exe, folder, tables):
    db = folder / "fresh db"
    con = duckdb.connect()
    con.execute("SET threads=1")
    for name, data in tables.items():
        path = folder / f"{name} input.csv"
        with path.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow([item.split()[0] for item in SCHEMAS[name].split(",")])
            writer.writerows(data)
        assert create(exe, db, name, path, 3) == len(data)
        con.execute(f"CREATE TABLE {name} ({SCHEMAS[name]})")
        placeholders = ",".join("?" for _ in data[0])
        con.executemany(f"INSERT INTO {name} VALUES ({placeholders})", data)
    return db, con


def generate(i, rng):
    a, b = sorted(rng.sample(range(-10, 11), 2))
    op = rng.choice(["<", "<=", ">", ">=", "=", "!=", "<>"])
    limit = rng.randint(0, 12)
    order = rng.choice(["ASC", "DESC"])
    tag = rng.choice(TEXTS[:7]).replace("'", "''")
    families = [
        ("range", f"SELECT id,x,y FROM events WHERE x BETWEEN {a} AND {b} AND y {op} 1"),
        ("text", f"SELECT tag,k FROM events WHERE tag {op} '{tag}'"),
        ("null", f"SELECT id,tag FROM events WHERE x IS NULL AND id>{a} ORDER BY id LIMIT {limit}"),
        ("global", f"SELECT COUNT(*),COUNT(x),SUM(y),MIN(tag),MAX(x),AVG(y) FROM events WHERE k {op} {a}"),
        ("groups", f"SELECT k,tag,COUNT(*),SUM(y),AVG(x) FROM events WHERE id>{a} GROUP BY k,tag"),
        ("floor", f"SELECT FLOOR(x) AS bin, COUNT(*) AS n FROM events WHERE y {op} {b} "
                  f"GROUP BY FLOOR(x) ORDER BY n DESC,bin ASC LIMIT {limit}"),
        ("top", f"SELECT id,x,y FROM events ORDER BY x {order},y DESC,id ASC LIMIT {limit}"),
        ("join", f"SELECT e.id,l.uid,l.title,e.x FROM events AS e JOIN labels AS l ON e.k=l.k WHERE e.x {op} {a}"),
        ("join_group", f"SELECT l.title,e.k,COUNT(*) AS n,AVG(e.x) FROM events AS e INNER JOIN labels AS l "
                       f"ON l.k=e.k WHERE e.y {op} {a} AND l.uid>{b} GROUP BY l.title,e.k "
                       f"ORDER BY n DESC,l.title,e.k LIMIT {limit}"),
        ("expr", f"SELECT id,y*2+{b},FLOOR(x*1.5) FROM events WHERE x+1 {op} {a} ORDER BY id"),
        ("mixed", f"SELECT tag,x FROM events WHERE k IS NOT NULL AND x >= {a} AND x <= {b}"),
        ("cross", f"SELECT e.id,l.uid FROM events AS e JOIN labels AS l ON e.k=l.k "
                  f"WHERE e.id>l.uid AND e.k {op} {a} ORDER BY e.id,l.uid LIMIT {limit}"),
    ]
    return families[i % len(families)]


def modes(i, sql):
    yield []
    if i % 7 == 0:
        yield ["--no-optimizer"]
        yield ["--threads", "4", "--batch-rows", "2"]
    if "JOIN" in sql and i % 3 != 1:
        for mode in ("hash", "nested"):
            yield ["--join", mode, "--batch-rows", "2"]


def execute(exe, db, con, case, tables, save=None):
    sql = case["sql"]
    cmd = [str(exe), "--db", str(db), "--format", "json", "--sql", sql, *case["flags"]]
    record = dict(case, tables=tables, command=cmd, duckdb=duckdb.__version__, python=platform.python_version(),
                  particledb=subprocess.check_output([exe, "--version"], text=True, timeout=10).strip())
    try:
        ref = con.execute(sql)
        expected = ref.fetchall()
        record["expected"] = expected
        result = subprocess.run(cmd, capture_output=True, encoding="utf-8", timeout=20)
        record.update(stdout=result.stdout, stderr=result.stderr, returncode=result.returncode)
        if result.returncode or result.stderr:
            raise AssertionError(result)
        actual = json.loads(result.stdout)
        if len(actual["columns"]) != len(ref.description):
            raise AssertionError("column count")
        check(actual["rows"], expected, "ORDER BY" in sql)
    except Exception as exc:
        record["error"] = repr(exc)
        dest = output_dir(ROOT / "work/failures" / f"{case['seed']}-{case['index']}")
        (dest / "case.json").write_text(json.dumps(record, indent=2), encoding="utf-8")
        print("Replay with --replay", dest, file=sys.stderr)
        raise
    if save:
        (output_dir(save) / "case.json").write_text(json.dumps(record, indent=2), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    parser.add_argument("--cases", type=int, default=200)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--replay", type=Path)
    parser.add_argument("--save-case", type=Path)
    args = parser.parse_args()
    exe = binary(args.bin)
    if args.replay:
        case = json.loads((args.replay / "case.json").read_text(encoding="utf-8"))
        with tempfile.TemporaryDirectory() as tmp:
            db, con = load(exe, Path(tmp), case["tables"])
            execute(exe, db, con, case, case["tables"])
            con.close()
        print("PASS replay", case["seed"], case["index"])
        return
    if args.cases < 1:
        parser.error("cases must be positive")
    rng = random.Random(args.seed)
    counts, configs = Counter(), Counter()
    for start in range(0, args.cases, 50):
        tables = dataset(rng)
        with tempfile.TemporaryDirectory() as tmp:
            db, con = load(exe, Path(tmp), tables)
            for i in range(start, min(start+50, args.cases)):
                family, sql = generate(i, rng)
                counts[family] += 1
                for flags in modes(i, sql):
                    case = dict(index=i, seed=args.seed, family=family, sql=sql, flags=flags)
                    execute(exe, db, con, case, tables, args.save_case if i == 0 and not flags else None)
                    configs[" ".join(flags) or "default"] += 1
            con.close()
    print(f"PASS seed={args.seed} cases={sum(counts.values())} executions={sum(configs.values())} differences=0")
    print(dict(counts), dict(configs))


if __name__ == "__main__":
    main()
