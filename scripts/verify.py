"""Run the local acceptance sequence, continuing independent checks after a failure."""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--full", action="store_true", help="Include the offline fixture and 100k benchmark")
parser.add_argument("--fetch-deps", action="store_true", help="Allow pinned CMake dependency downloads")
args = parser.parse_args()
failures = []


def step(*cmd, timeout=1200):
    print("+", *cmd, flush=True)
    try:
        subprocess.run(cmd, cwd=ROOT, check=True, timeout=timeout)
    except (OSError, subprocess.SubprocessError) as error:
        print("FAIL", error, file=sys.stderr, flush=True)
        failures.append(cmd)
        return False
    return True


for preset in ["debug", "release"]:
    extra = ["-DPDB_FETCH_DEPS=ON"] if args.fetch_deps else []
    configured = step("cmake", "--preset", preset, *extra)
    if not configured or not step("cmake", "--build", "--preset", preset):
        print("BLOCKED tests for", preset)
        continue
    step("ctest", "--preset", preset, "--output-on-failure")
    exe = f"build/{preset}/particledb"
    if preset == "debug":
        step(sys.executable, "scripts/smoke.py", "--bin", exe)
        step(sys.executable, "tests/differential/run.py", "--bin", exe, "--seed", "42", "--cases", "200")
    elif args.full:
        step(sys.executable, "scripts/cern_demo.py", "--bin", exe, "--fixture", "--out", "work/fixture")
        step(sys.executable, "scripts/benchmark.py", "--bin", exe, "--rows", "100000",
             "--seed", "42", "--threads", "1,2,4", "--repeats", "7", "--out", "work/bench")
for failure in failures:
    print("FAILED:", *failure)
if failures:
    raise SystemExit(1)
print("PASS requested local checks")
