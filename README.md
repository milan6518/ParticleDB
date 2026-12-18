# ParticleDB

```sql
SELECT d.name AS detector, COUNT(*) AS n, AVG(e.energy) AS avg_energy
FROM events AS e INNER JOIN detectors AS d ON e.detector_id = d.id
WHERE e.M BETWEEN 90 AND 110
GROUP BY d.name ORDER BY n DESC, detector ASC;
```

```csv
detector,n,avg_energy
Beta,3,65
Alpha,1,50
Gamma,1,80
```

Beta includes three events and two known energies, 60 and 70. A missing energy contributes to COUNT(*) and is skipped by AVG. This is [Q2](examples/q2.sql) on the small synthetic example.

ParticleDB is an embedded C++20 analytical column store. It imports CSV into immutable local tables, binds a SQL subset, plans scans, joins and aggregates, and executes them in typed batches. The command line and library run without Python, DuckDB or a network connection. DuckDB is an external testing and measurement reference.

## Build from a clean checkout

Run in the project root on Linux or Ubuntu 24.04 in WSL2. Keep separate source/build trees for Windows and Linux. Use GCC 13+ or Clang 17+, Ninja, CMake 3.24+ and Python 3.10+ for tests. The development packages were exercised with CPython 3.14. Commands for a system with apt follow.

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build git gdb python3-venv libgtest-dev libbenchmark-dev
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements-dev.txt
cmake --preset debug
cmake --build --preset debug
ctest --preset debug --output-on-failure
cmake --preset release
cmake --build --preset release
ctest --preset release --output-on-failure
```

Missing test libraries can be downloaded explicitly by adding `-DPDB_FETCH_DEPS=ON` to configure. The archives are pinned by version and SHA-256. For offline source builds, unpack GoogleTest 1.15.2 and Google Benchmark 1.9.1 in work/deps/googletest-1.15.2 and work/deps/benchmark-1.9.1. The release preset includes measurement tools. To build only the CLI and library without any test dependencies, run the following.

```sh
cmake -S . -B build/core -G Ninja -DBUILD_TESTING=OFF -DPDB_BUILD_BENCHMARKS=OFF
cmake --build build/core
./build/core/particledb --version
```

## Reproduce the example

```sh
python scripts/smoke.py --bin build/debug/particledb
python scripts/lessons.py --bin build/debug/particledb
python scripts/prepare_debug.py --bin build/debug/particledb
./build/debug/particledb --db work/debug-demo --format csv --file examples/q2.sql
./build/debug/particledb --db work/debug-demo --threads 2 --format json --file examples/q5.sql
```

The smoke test uses temporary directories. The debugger setup stages a persistent example with two rows per block and refuses to replace different tables. To start a separate database, choose a fresh directory. A second CREATE with the same name fails.

```sh
./build/debug/particledb --db work/demo --sql "CREATE TABLE events FROM 'examples/events.csv'"
./build/debug/particledb --db work/demo --sql "CREATE TABLE detectors FROM 'examples/detectors.csv'"
./build/debug/particledb --db work/demo --sql "SELECT COUNT(*) AS n, COUNT(M) AS known FROM events" --format csv
./build/debug/particledb --db work/demo
```

Expect 8 rows and 7 known masses. In the REPL try `.tables`, `.schema events`, a SELECT terminated by a semicolon, and `.quit`. For the two-row blocks in work/debug-demo, `EXPLAIN ANALYZE SELECT COUNT(*) AS n FROM events WHERE M >= 100;` skips 2 of 4 blocks, requests 34 data bytes and scans 4 candidate rows. Two pass the filter. The root emits one row. Plain EXPLAIN reads only metadata.

## Local Windows build

The local verification used Windows 11, MSYS2 UCRT64 GCC 16.2, CMake 3.31.6, Ninja 1.13.2 and CPython 3.14 in a virtual environment. In PowerShell use a Windows CPython launcher and put the UCRT64 toolchain on PATH. The same configure and test presets work in a clean Windows build tree.

```powershell
py -3.14 -m venv .venv
$env:Path = "$PWD\.venv\Scripts;C:\msys64\ucrt64\bin;$env:Path"
python -m pip install cmake==3.31.6 ninja==1.13.2 -r requirements-dev.txt
cmake --preset debug -DCMAKE_CXX_COMPILER=g++ -DPDB_FETCH_DEPS=ON
cmake --build --preset debug
ctest --preset debug --output-on-failure
python scripts/smoke.py --bin build/debug/particledb.exe
```

If the launcher cannot find Python, use the full path to the installed CPython executable. In an already prepared workspace just run `.\.venv\Scripts\python.exe scripts/smoke.py --bin build/debug/particledb.exe` with the compiler runtime DLLs on PATH. On this Windows toolchain the sanitizer runtime libraries are missing. Linux CI is configured, and remote status has not been observed.

## Verification and measurements

```sh
python scripts/verify.py --full
python tests/differential/run.py --bin build/debug/particledb --seed 917 --cases 1000
cmake --preset asan
cmake --build --preset asan
ctest --preset asan --output-on-failure
cmake --preset tsan
cmake --build --preset tsan
ctest --preset tsan --output-on-failure
```

Without --full the verification script runs both builds, CTest, smoke and 200 differential queries. The full run adds the offline histogram and benchmarks 2–6. The [measurement guide](docs/benchmarks.md) includes the Google Benchmark layout test, exact queries, raw samples, local medians, uncertainty and profiling. For example, the ordered 100,000-row range query skipped 11 of 13 blocks. The same shuffled rows allowed zero skips.

The [CERN demo](docs/cern.md) validates educational [CMS dimuon data](https://opendata.cern.ch/record/700) against a separate filtered count and DuckDB. The [local histogram](docs/results/cern/histogram.png) covers 573 of 100,000 events. Download is optional and explicit.

```sh
python scripts/cern_demo.py --bin build/release/particledb --fixture --out work/fixture
python scripts/cern_demo.py --bin build/release/particledb --download --out work/cern
```

## Limits and guides

One client, one import at a time and enough RAM for intermediate and final results are required. SELECT supports at most one inner equality join. Joins are serial. No server, transactions, updates, compression, disk spilling or complete SQL dialect. Vectorized here means typed batch execution. The binary format has no checksum or power-loss recovery protocol.

- [Public API, ownership, planning and threads](docs/architecture.md)
- [SQL, input limits and CLI options](docs/sql.md)
- [Import and on-disk format](docs/storage.md)
