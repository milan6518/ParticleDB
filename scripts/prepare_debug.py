"""Stage Q2 and Q5 in a private directory. Never replace an existing table."""
import argparse
import filecmp
import tempfile
from pathlib import Path

from common import binary, create, invoke

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--bin", required=True)
args = parser.parse_args()
exe = binary(args.bin)
db = ROOT / "work/debug-demo"
db.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=db.parent) as tmp:
    stage = Path(tmp)
    for table in ("events", "detectors"):
        create(exe, stage, table, ROOT / f"examples/{table}.csv", 2)
    for path in stage.glob("*.pdb"):
        existing = db / path.name
        if existing.exists() and not filecmp.cmp(path, existing, shallow=False):
            raise SystemExit(f"{existing} differs from the example. Preserve it and choose a fresh demo directory.")
    for path in stage.glob("*.pdb"):
        target = db / path.name
        if not target.exists():
            target.hardlink_to(path)
for i in (2, 5):
    print(invoke(exe, db, "--join", "hash", "--batch-rows", 2, "--file", ROOT / f"examples/q{i}.sql"))
