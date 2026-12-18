# Reproduction and local measurements

From an activated development environment in the project root, use a Release build with debug symbols. The scripts create private databases and choose a numbered child if an output folder is occupied. Use the printed path for subsequent commands.

```sh
cmake --preset release
cmake --build --preset release
python scripts/benchmark.py --bin build/release/particledb --rows 100000 --seed 42 --threads 1,2,4,8 --repeats 7 --out work/measured
./build/release/pdb_bench --benchmark_out=work/measured/micro.json --benchmark_out_format=json --benchmark_min_time=0.1s --benchmark_repetitions=7 --benchmark_display_aggregates_only=true
python scripts/layout_summary.py work/measured/micro.json
```

This is synthetic data. The table has eight columns, 256 possible detector IDs and unique event IDs. The sorted copy is a permutation of exactly the same rows. Generation is chunked, keeping one numeric matrix plus a sort permutation in memory. Before writing, the script checks estimated RAM (170 bytes/row plus 512 MiB) and disk (750 bytes/row plus 128 MiB). These are estimates, not resource reservations. Larger SQL experiments are opt-in. Use the same command with `--rows 1000000` or `--rows 10000000` and a fresh output path. For the latter allow roughly 2.1 GiB free RAM and 7.1 GiB disk or more. The join always uses at most 2,048 events by 256 detectors.

For generation alone run `python scripts/generate.py --rows 1000000 --seed 42 --out work/one-million`. The [large generator checks](results/measured/generator.json) record row counts, byte lengths and hashes for both orders at one and ten million rows. The large CSV files were generated in temporary directories. The SQL timing results below use 100,000 rows.

## Evidence and scope

All six experiments below ran locally on Windows 11 with GCC 16.2, eight logical CPUs and DuckDB 2.0.1. See [environment and exact SQL](results/measured/environment.json), [raw query times](results/measured/raw.csv), [summary with IQR](results/measured/summary.csv), [layout samples](results/measured/micro.json) and [layout summary](results/measured/micro.csv). The layout export omits the host name and normalizes the executable path. There was no Git revision. OS cache was uncontrolled. Each query has two warmups and seven measured calls. Configuration order and database order are shuffled with seed 42. The small sample and background activity limit conclusions. No speed threshold is tested.

1. **Memory layout.** The same ordered additions were checked for equality before timing. Google Benchmark's `scan<false>` traverses rows of six doubles, `scan<true>` a contiguous mass vector. Median wall times were 105.50 and 97.48 µs at 100,000 entries, 2.036 and 1.020 ms at one million. This isolates layout from query parsing, file I/O and NULL handling.
2. **Group by detector.** See the table and [thread plot](results/measured/threads.png). Requested p is used in efficiency T1/(p×Tp). The active counts are observed in a separate ANALYZE pass. Four workers were slower than two here. Only 13 blocks are shared, and each task constructs and merges states for up to 256 groups. Dispatch, memory traffic and merge costs compete with useful work. Eight workers reached about 25% efficiency. These data alone do not identify a bandwidth ceiling.
3. **Block elimination.** For M BETWEEN 90 AND 92 on sorted data, 11 of 13 blocks were skipped. Bytes fell from 812,500 to 133,120 and median time from 3.236 to 0.661 ms. Random order skipped zero blocks in either configuration. Median times were 4.063 ms with checks and 3.419 ms without. The extra range check cannot save data reads here. [See both orders](results/measured/pruning.png).
4. **Join.** Over the limited input, forced hash and nested medians were 0.540 and 1.344 ms. Both gave the same ordered 256 groups as DuckDB. [Join plot](results/measured/join.png).
5. **Sizes.** At batch 1024 the block sizes 1024, 8192 and 65536 gave 4.603, 6.710 and 4.729 ms. At block 8192, batch sizes 128, 1024 and 4096 gave 6.684, 5.410 and 7.266 ms. Even nominally identical controls varied. Repeat before choosing a default. [Size plot](results/measured/sizes.png).
6. **External baseline.** The C++ runner holds one Database open and times SQL through owned result chunks. It digests rows outside the interval. The Python baseline holds one DuckDB connection open and times execute through fetchall, including conversion to Python objects. Both systems first answer the same SQL for comparison. The [import log](results/measured/imports.csv) records one preparation per table, separately from repeated SELECTs. ParticleDB's CLI import includes process startup, validation and close. DuckDB uses typed CREATE and COPY on an open connection. These are setup observations, not a repeated import speed comparison.

| Threads | Active partitions | ParticleDB ms | IQR ms | Speedup | Efficiency | DuckDB ms |
|---:|---:|---:|---:|---:|---:|---:|
|1|1|6.222|0.696|1.00|100%|2.082|
|2|2|3.592|0.238|1.73|86.6%|1.902|
|4|4|3.994|0.295|1.56|38.9%|1.871|
|8|8|3.148|0.317|1.98|24.7%|2.118|

A [separate repeated import series](results/measured/import_summary.csv) uses fresh database directories, two warmups and seven measured imports of 100,000 events per engine with the same seed. See the [raw import samples](results/measured/import_raw.csv). ParticleDB at block 8192 took a median 205.060 ms including the CLI process. DuckDB took 181.194 ms including opening a file-backed connection, setting one thread, CREATE, COPY, a count check and close. The API boundaries differ. These figures are independent of the one-off table preparations and the in-process SELECT measurements.

## Profile and controlled change

The local Windows machine had neither WSL, Linux perf nor Valgrind. A separate GCC Release build with `-pg` ran the group query 80 times after two warmups, but gprof produced no attributed samples. No function-level sampling result is claimed. Engine-level EXPLAIN ANALYZE showed the scan consuming a median 6.088 ms in a median 8.588 ms execution. Inspection of Metadata::read found an istream read and generic value construction for every eight-byte value. The replacement reads the numeric segment in one call and decodes into a reserved typed vector, retaining mask, byte order, finite range and NULL checks.

The [paired configuration data](results/measured/profile.csv) cover two series of 21 repeats before and after, each with two warmups and the same imported table, query, compiler, one thread and block/batch 8192/1024. The separate ANALYZE series yielded 3.320 ms scan and 5.817 ms execution medians after the change. The in-process runner went from 9.452 to 5.100 ms with the same digest and 256 rows. These sequential series are sensitive to system load. Times from the two instruments must not be added.

To generate a persistent input for independent profiling, choose new paths for the CSV and database. Run these commands on Linux after the benchmark script has generated group-1.sql.

```sh
python scripts/generate.py --rows 100000 --seed 42 --out work/profile
./build/release/particledb --db work/profile/db --sql "CREATE TABLE events FROM 'work/profile/events.csv'"
./build/release/pdb_query_bench --db work/profile/db --file work/measured/group-1.sql --threads 1 --warmup 2 --repeats 21
perf stat ./build/release/pdb_query_bench --db work/profile/db --file work/measured/group-1.sql --threads 1 --warmup 2 --repeats 80
perf record -g --call-graph dwarf -o work/perf.data ./build/release/pdb_query_bench --db work/profile/db --file work/measured/group-1.sql --threads 1 --warmup 2 --repeats 80
perf report -i work/perf.data
valgrind --tool=callgrind --callgrind-out-file=work/callgrind.out ./build/release/pdb_query_bench --db work/profile/db --file work/measured/group-1.sql --threads 1 --warmup 2 --repeats 7
```
