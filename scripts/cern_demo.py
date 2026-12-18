"""Validate two mass histograms using ParticleDB and an independent typed DuckDB query."""
import argparse
import csv
import hashlib
import json
import math
import shutil
import tempfile
import urllib.parse
import urllib.request
import zlib
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

import duckdb
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from common import binary, create, output_dir, query

RECORD = "https://opendata.cern.ch/record/700"
API = "https://opendata.cern.ch/api/records/700"
NAME = "MuRun2010B.csv"
DOI = "10.7483/OPENDATA.CMS.CB8H.MFFA"
FIXTURE = Path(__file__).resolve().parents[1] / "tests/fixtures/dimuon.csv"


def checksum(path, algorithm="sha256"):
    if algorithm.lower() == "adler32":
        value = 1
        with path.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                value = zlib.adler32(chunk, value)
        return f"{value:08x}"
    h = hashlib.new(algorithm)
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def entries(meta):
    if isinstance(meta, dict):
        if any(str(meta.get(key, "")).split("/")[-1] == NAME for key in ("key", "name", "filename", "uri")):
            yield meta
        for v in meta.values():
            yield from entries(v)
    elif isinstance(meta, list):
        for item in meta:
            yield from entries(item)


def download(out):
    try:
        with urllib.request.urlopen(API, timeout=45) as stream:
            metadata = json.load(stream)
        entry = next(entries(metadata))
        links = entry.get("links", {})
        link = links.get("content") or links.get("download") or entry.get("url") or f"{RECORD}/files/{NAME}"
        link = urllib.parse.urljoin(RECORD, link)
        if not link.startswith("https://opendata.cern.ch/"):
            link = f"{RECORD}/files/{NAME}"
        path = out / NAME
        with urllib.request.urlopen(link, timeout=120) as src, path.open("xb") as dst:
            shutil.copyfileobj(src, dst)
        expected = entry.get("checksum")
        if expected:
            algorithm, digest = expected.split(":", 1)
            if checksum(path, algorithm).lower() != digest.lower():
                raise ValueError(f"Checksum mismatch for {NAME}")
        (out / "file-metadata.json").write_text(json.dumps(entry, indent=2), encoding="utf-8")
        return path, expected
    except Exception as error:
        raise SystemExit(f"Download or verification failed ({error}). Open {RECORD}, download only "
                         f"{NAME} and replace --download with --input /path/to/{NAME}") from error


def clean(path, out):
    counts = Counter(records=0, valid=0, empty=0, nonnumeric=0, nonfinite=0)
    values = []
    with path.open(encoding="utf-8-sig", newline="") as src, out.open("w", encoding="utf-8", newline="") as dst:
        reader = csv.reader(src)
        header = next(reader)
        print("Source header:", header)
        names = [x.strip() for x in header]
        if names.count("M") != 1:
            raise ValueError("Expected a single M column")
        idx = names.index("M")
        writer = csv.writer(dst)
        writer.writerow(["event_id", "M"])
        for i, row in enumerate(reader, 1):
            counts["records"] += 1
            token = row[idx].strip() if idx < len(row) else ""
            mass = None
            if not token:
                counts["empty"] += 1
            else:
                try:
                    number = float(token)
                except ValueError:
                    counts["nonnumeric"] += 1
                else:
                    if math.isfinite(number):
                        mass = number
                        counts["valid"] += 1
                    else:
                        counts["nonfinite"] += 1
            writer.writerow([i, mass])
            values.append(mass)
    return header, counts, values


def histogram(exe, db, con, lo, hi, path, title):
    condition = f"M BETWEEN {lo} AND {hi}"
    sql = (f"SELECT FLOOR(M) AS mass_bin, COUNT(*) AS events FROM collisions WHERE {condition} "
           "GROUP BY FLOOR(M) ORDER BY mass_bin")
    rows = query(exe, db, sql)["rows"]
    count = query(exe, db, "SELECT COUNT(*) FROM collisions WHERE " + condition)["rows"][0][0]
    if sum(n for _, n in rows) != count or rows != [list(r) for r in con.execute(sql).fetchall()]:
        raise RuntimeError("Histogram differs from filtered count or DuckDB")
    with path.with_suffix(".csv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(["mass_bin", "events"])
        writer.writerows(rows)
    bins = dict(rows)
    xs = list(range(lo, hi+1))
    fig, ax = plt.subplots(figsize=(10, 5), layout="constrained")
    ax.bar(xs, [bins.get(i, 0) for i in xs], width=.93, align="edge", color="#156b87")
    ax.set(title=f"{title}  |  {lo} ≤ M ≤ {hi} GeV", xlabel="Dimuon invariant mass M [GeV]",
           ylabel="Events per 1 GeV bin", xlim=(lo-0.3, hi+1.3))
    ax.grid(axis="y", alpha=.22)
    ax.set_axisbelow(True)
    fig.savefig(path.with_suffix(".png"), dpi=150)
    plt.close(fig)
    maximum = max(bins.values(), default=None)
    return dict(sql=sql, count=count, bins=len(rows), peaks=[r for r in rows if r[1] == maximum],
                cross_check="ParticleDB COUNT and DuckDB histogram PASS")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    parser.add_argument("--out", required=True)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--download", action="store_true")
    group.add_argument("--input", type=Path)
    group.add_argument("--fixture", action="store_true")
    args = parser.parse_args()
    exe = binary(args.bin)
    out = output_dir(args.out)
    expected = date = None
    if args.download:
        source, expected = download(out)
        date = datetime.now(timezone.utc).isoformat()
    else:
        source = FIXTURE if args.fixture else args.input
    fixture = args.fixture or source.resolve() == FIXTURE.resolve()
    title = "SYNTHETIC FIXTURE" if fixture else "CMS Run2010B" if args.download else "Local dimuon input"
    cleaned = out / "clean.csv"
    header, counts, values = clean(source, cleaned)
    expected_size = 13 if fixture else 100000
    report = dict(label=title, source=source.name, header=header, sha256=checksum(source), counts=counts,
                  published_checksum=expected, downloaded_utc=date, expected_records=expected_size,
                  size_matches=expected_size == counts["records"], doi=None if fixture else DOI)
    print(title, counts)
    if not report["size_matches"]:
        print(f"WARNING: expected {expected_size} records, found {counts['records']}")
    if not counts["valid"]:
        (out / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        raise SystemExit("No finite mass to establish a numeric column")
    with tempfile.TemporaryDirectory() as folder, duckdb.connect() as con:
        db = Path(folder) / "collisions"
        if create(exe, db, "collisions", cleaned) != counts["records"]:
            raise RuntimeError("Import count mismatch")
        con.execute("CREATE TABLE collisions AS SELECT unnest(?::DOUBLE[]) AS M", [values])
        report["window"] = histogram(exe, db, con, 70, 110, out / "histogram", title)
        report["wide"] = histogram(exe, db, con, 2, 110, out / "wide", title)
    if fixture:
        assert counts == dict(records=13, valid=9, empty=1, nonnumeric=1, nonfinite=2)
        assert report["window"]["count"] == 7 and report["wide"]["count"] == 9
    (out / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
