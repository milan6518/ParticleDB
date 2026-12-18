"""Run the five reference queries against a fresh database, without external packages."""
import argparse
import csv
import io
import json
import tempfile
from pathlib import Path

from common import binary, create, invoke, query

EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
EXPECTED = [
    (["bin", "n"], [[90, 1], [91, 2], [92, 1], [105, 1], [110, 1]]),
    (["detector", "n", "avg_energy"], [["Beta", 3, 65], ["Alpha", 1, 50], ["Gamma", 1, 80]]),
    (["n", "s", "lo", "a"], [[0, None, None, None]]),
    (["id", "M"], [[8, 110], [4, 105], [5, 92.1]]),
]


def smoke(exe, tmp):
    db = tmp / "database with spaces"
    for name, count in [("events", 8), ("detectors", 3)]:
        path = tmp / f"{name} copy's data.csv"
        path.write_bytes((EXAMPLES / f"{name}.csv").read_bytes())
        assert create(exe, db, name, path, 2) == count

    def run(*args, **kwargs):
        return invoke(exe, db, *args, **kwargs)

    assert query(exe, db, "select 'Šuma 東京' from events limit 1")["rows"] == [["Šuma 東京"]]
    counts = "SELECT COUNT(*) AS n, COUNT(M) AS known FROM events;"
    assert run("--sql", counts, "--format", "csv") == "n,known\n8,7\n"
    for number, (header, expected) in enumerate(EXPECTED, 1):
        args = ["--file", EXAMPLES / f"q{number}.sql", "--threads", "2"]
        obj = json.loads(run(*args, "--format", "json"))
        assert [c["name"] for c in obj["columns"]] == header
        assert obj["rows"] == expected, obj
        data = run(*args, "--format", "csv")
        print(f"Q{number}\n{data}", end="")
        parsed = list(csv.reader(io.StringIO(data)))
        assert parsed[0] == header and len(parsed) == len(expected) + 1
        for actual, row in zip(parsed[1:], expected, strict=True):
            for value, ref in zip(actual, row, strict=True):
                if isinstance(ref, (float, int)):
                    assert float(value) == ref
                else:
                    assert value == (ref if ref is not None else r"\N")
    for flags, scanned, size in [([], 4, 34), (["--no-pruning"], 8, 68),
                                 (["--no-optimizer"], 8, 272)]:
        data = run("--file", EXAMPLES / "q5.sql", "--format", "json", *flags)
        plan = json.loads(data)["plan"]
        scan, filt = plan["nodes"][:2]
        assert scan["blocks_total"] == 4 and scan["blocks_skipped"] == (2 if not flags else 0)
        assert scan["rows_scanned"] == scanned and scan["bytes_read"] == size
        assert filt["rows_out"] == 2 and plan["nodes"][plan["root"]]["rows_out"] == 1
        print("Q5", flags, scan)
    assert query(exe, db, "select count(*) as n from events where M>=100")["rows"] == [[2]]
    run("--file", EXAMPLES / "q5.sql", "--format", "csv", code=2)
    sql = """select 'a"b', 'd\\c', 'one
two', '\\N', '', NULL from events limit 1"""
    assert query(exe, db, sql)["rows"] == [['a"b', 'd\\c', 'one\ntwo', '\\N', '', None]]
    assert run("--sql", sql, "--format", "csv").endswith(',"\\N","",\\N\n')
    assert "a;b" in run(data="select 'a;b'\nfrom events limit 1;\n.quit\n")
    for bad in ["select from events", "select id from events; select M from events",
                "select distinct M from events", "select id from events where id=1 or id=2",
                "select energy, count(*) from events", "select * from events limit -1"]:
        assert not run("--sql", bad, code=2)
    print("PASS Q1-Q5, persistence, formats, REPL and SQL errors")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        smoke(binary(args.bin), Path(folder))
