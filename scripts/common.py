"""Shared CLI utilities. All runs use explicit database directories."""
import json
import subprocess
from pathlib import Path


def binary(path):
    path = Path(path).resolve()
    if not path.is_file() and path.with_suffix(".exe").is_file():
        path = path.with_suffix(".exe")
    if not path.is_file():
        raise FileNotFoundError(path)
    return path


def output_dir(path):
    path = Path(path).resolve()
    path.mkdir(parents=True, exist_ok=True)
    if any(path.iterdir()):
        for i in range(1, 1000000):
            try:
                child = path / f"run-{i:04d}"
                child.mkdir()
                path = child
                break
            except FileExistsError:
                continue
        else:
            raise RuntimeError("Cannot allocate output directory")
    print(f"Output: {path}", flush=True)
    return path


def invoke(exe, db, *args, code=0, data=None, timeout=30):
    cmd = [str(binary(exe)), "--db", str(db), *map(str, args)]
    p = subprocess.run(cmd, input=data, capture_output=True, encoding="utf-8", timeout=timeout)
    if p.returncode != code or (code == 0 and p.stderr and data is None):
        raise RuntimeError(f"{cmd!r} returned {p.returncode}\n{p.stdout}\n{p.stderr}")
    return p.stdout


def query(exe, db, sql, *args, timeout=30):
    return json.loads(invoke(exe, db, "--format", "json", "--sql", sql, *args, timeout=timeout))


def create(exe, db, name, path, block=8192):
    csv_path = str(Path(path).resolve()).replace("'", "''")
    return query(exe, db, f"CREATE TABLE {name} FROM '{csv_path}'", "--block-rows", block,
                 timeout=1800)["rows"]
