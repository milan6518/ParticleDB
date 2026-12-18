"""Executable checks for the eight study sessions. Uses only the standard library."""
import argparse
import statistics
import struct
import tempfile
from pathlib import Path

from common import binary, create, invoke, query

ROOT = Path(__file__).resolve().parents[1]


def verify(exe, folder):
    db = folder / "exercises"
    events = ROOT / "examples/events.csv"
    create(exe, db, "events", events, 2)
    create(exe, db, "detectors", ROOT / "examples/detectors.csv", 2)
    changed = folder / "changed.csv"
    changed.write_text(events.read_text().replace("89.7", ""), encoding="utf-8")
    create(exe, db, "changed", changed, 8)

    def rows(sql, *flags):
        return query(exe, db, sql, *flags)["rows"]

    def plan(sql, *flags):
        return query(exe, db, "EXPLAIN ANALYZE " + sql, *flags)["plan"]

    assert rows("SELECT COUNT(*),COUNT(M) FROM changed") == [[8, 6]]
    assert (db / "changed.pdb").read_bytes()[72 + 2*65] == 0xde
    print("1  Missing mass: 0xDE, COUNT(M) = 6")

    original = db / "events.pdb"
    data = original.read_bytes()
    directory = struct.unpack_from("<Q", data, 32)[0]
    second_mass = struct.unpack_from("<Q", data, directory + (4+4*37) + 4 + 2*37)[0]
    assert (directory, second_mass, len(data)) == (344, 174, 952)
    assert struct.unpack_from("<Bdd", data, second_mass) == (3, 91.8, 105.0)
    broken = folder / "copy"
    broken.mkdir()
    (broken / "events.pdb").write_bytes(data[:-3])
    invoke(exe, broken, "--sql", "SELECT M FROM events", code=3)
    assert original.read_bytes() == data
    print("2  Directory = 344, second M = 174, truncated copy rejected")

    for sql in ["SELECT FROM events", "SELECT missing FROM events"]:
        invoke(exe, db, "--sql", sql, code=2)
    assert rows("SELECT 5-2-1 FROM events LIMIT 1") == [[2]]
    print("3  Syntax and binding errors rejected, left association verified")

    q4 = (ROOT / "examples/q4.sql").read_text()
    for batch, expected in [(1, 8), (3, 4), (1024, 4)]:
        assert plan(q4, "--batch-rows", batch)["nodes"][0]["batches"] == expected
    numbers = folder / "numbers.csv"
    numbers.write_text("v\n1\n3\n5\n7\n", encoding="ascii")
    create(exe, db, "numbers", numbers, 1)
    assert rows("SELECT AVG(v) FROM numbers", "--threads", 4) == [[4]]
    print("4  Scan batches = 8, 4, 4. AVG = 4")

    hundred = folder / "hundred.csv"
    hundred.write_text("k\n" + "1\n"*100, encoding="ascii")
    create(exe, db, "many", hundred, 20)
    sql = "SELECT COUNT(*) FROM many AS a JOIN many AS b ON a.k=b.k"
    for mode in ["hash", "nested"]:
        metrics = plan(sql, "--join", mode, "--batch-rows", 2)
        join = next(n for n in metrics["nodes"] if n["name"] == "Join")
        assert (join["rows_out"], join["batches"]) == (10000, 5000)
    print("5  100 x 100 equal keys: 10000 pairs, 5000 batches")

    assert rows("SELECT id FROM events WHERE id>=2 ORDER BY id LIMIT 1") == [[2]]
    assert rows("SELECT id FROM events WHERE id>2 ORDER BY id LIMIT 1") == [[3]]
    sql = "SELECT COUNT(*) FROM events WHERE M>=100"
    for flags, size in [([], 34), (["--no-pruning"], 68), (["--no-optimizer"], 272)]:
        assert plan(sql, *flags)["nodes"][0]["bytes_read"] == size
    print("6  Read bytes = 34, 68, 272")

    for threads in (1, 4):
        samples = [plan(sql, "--threads", threads) for _ in range(7)]
        assert all(p["partitions"] == threads for p in samples)
        print(f"7  {threads} requested, median wall ns =",
              statistics.median(p["execution_ns"] for p in samples))
    invoke(exe, db, "--threads", 4, "--sql", "SELECT id+9223372036854775807 FROM events", code=3)

    detectors = folder / "copy.csv"
    detectors.write_text((ROOT / "examples/detectors.csv").read_text().rstrip() + "\n20,BetaBackup\n",
                         encoding="utf-8")
    create(exe, db, "backup", detectors, 2)
    q2 = (ROOT / "examples/q2.sql").read_text()
    extra = rows(q2.replace("detectors", "backup"))
    assert len(extra) == 4 and sum(n for _, n, _ in extra) == 8
    assert extra[1] == ["BetaBackup", 3, 65]
    assert rows(q2.replace("BETWEEN 90 AND 110", "> 91")) == [
        ["Beta", 2, 65], ["Alpha", 1, 50], ["Gamma", 1, 80]]
    print("8  Duplicate detector and M > 91 variants verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        verify(binary(args.bin), Path(tmp))
