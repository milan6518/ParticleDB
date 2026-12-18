# Architecture and ownership

## Following a request

The CLI parses options, reads one bounded UTF-8 command or runs the multiline REPL, and renders a result. The core has no terminal dependency. A library caller can link `particledb_core` and use the same public API.

```cpp
#include <particledb/database.hpp>
#include <particledb/profile.hpp>

pdb::QueryResult top_three() {
    pdb::Options options;
    options.db = "work/debug-demo";
    options.threads = 2;
    pdb::Database database(options);
    return database.execute("SELECT id, M FROM events ORDER BY M DESC, id LIMIT 3");
}
```

Database owns immutable options, a catalog and, when requested, a long-lived pool. Call execute serially. Returned chunks own their columns, strings and masks. A result can outlive both executor and database. Iterate over chunk.size() active rows using chunk.get(column, row). QueryResult::profile is populated for EXPLAIN, while created and imported carry a CREATE result. DbError reports SQL errors (2), data or execution errors (3) and internal errors (1). File paths are relative to the process working directory. There is one client and no concurrency between queries and imports.

| Step | Entry point | Transformation |
|---|---|---|
| Parse | [lex, Parser::run](../src/sql/parser.cpp) | Owned tokens with byte spans and one-based positions become a Create, Select or Explain. |
| Bind | [bindQuery](../src/sql/binder.cpp) | Resolve aliases against metadata, check types and groups, assign output names and sort slots. |
| Plan | [Plan::rebuild](../src/plan/logical.cpp) | Build a postorder tree, with child IDs smaller than parents. Propagate required ColumnIds from the root. |
| Rewrite | [optimize](../src/plan/optimizer.cpp) | Copy the initial plan, fold safe constants, push single-side filters and required columns, enable block checks. |
| Physical planning | [physical and makeOperator](../src/execution/operators.cpp) | Select operator implementations and recursively attach owned children. The join threshold uses metadata. |
| Execution | [runPlan](../src/parallel/execute.cpp) | Run the tree directly or construct partial pipelines and merge before global sorting and limiting. |
| Explain | [describeProfile](../src/profile/profile.cpp) | Describe physical choices and serialize measured counters by stable node ID. |

Catalog metadata addresses remain valid throughout a query. Plans borrow metadata and own expressions, flags and mappings. A ColumnId is the source instance and original schema index. Plan::slots translates it to the compact physical index. An alias in a self-join therefore receives a distinct identity. Aggregate output starts with group keys and continues with aggregate states in item order. Project applies the saved mapping before Sort uses output slots.

## Q2 through the tree

```text
Sort n DESC, detector ASC
  Project detector, n, avg_energy
    Aggregate d.name, count(*), avg(e.energy)
      Join e.detector_id = d.id
        Filter e.M BETWEEN 90 AND 110
          Scan events [detector_id, M, energy]
        Scan detectors [id, name]
```

Each operator is owned through unique_ptr. Open initializes children and local state. Next returns a nonempty active chunk or permanent EOF. Close releases resources, and RAII also closes streams and destroys partial trees on exceptions. Scan opens a local file, reads selected segments, then emits at most batch_rows at a time. A chunk can carry only a row count, which is enough for COUNT(*). A physical row count and optional selection vector keep the distinction between original and active positions. Filter composes selections and skips empty batches. Project packs selected values into independently owned columns. Arithmetic dispatch happens over typed arrays. No manual SIMD is used.

The [join implementations](../src/execution/join.cpp) materialize the smaller input, choosing the right on ties. Auto selects nested when L×R ≤ 4096 using division to avoid overflow. Hash maps each non-NULL key to all build indices. Its cursor, probe chunk and probe row survive each batch boundary. A match emits columns in logical left-to-right order regardless of build side. The expected cost is O(L + R + Z) for Z matches, with quadratic behavior possible for severe collisions or a quadratic output. Nested carries a cursor over the same owned build data. After filtering six events, five pairs survive and Beta has three rows but two known energies. Sort buffers output and sorts an index permutation. Limit truncates only the final partial batch.

## Workers and instrumentation

For a single table with enough blocks, the coordinator divides [0,K) into min(threads,K) contiguous intervals. Pool workers dequeue packaged tasks under a mutex and release it before execution. Each task owns a stream, metrics, chunks and partial groups. No worker waits on a job from its own queue. Futures are drained even on error. Projection batches are concatenated in interval order. Group states merge in that same order, then the coordinator finalizes groups. Sort and Limit remain global. Small scans and joins use the serial path. The queue drains before workers join during destruction.

EXPLAIN only reads metadata. EXPLAIN ANALYZE executes the planned SELECT once and returns the profile. IDs refer to positions in the postorder nodes array. Counters record active rows, successful batches and inclusive open/next times in nanoseconds. For parallel pipelines the worker node times are summed, while parent operators on the coordinator include only their own stage. The worker_ns sum and separate execution_ns wall clock overlap. Do not sum inclusive node times to compute latency. A direct serial execution counts the coordinator as one executing worker. A zero-block input has no scan partitions. The workers field counts distinct executing thread IDs for parallel tasks, independently of partition count. The bytes_read counter excludes catalog and metadata bytes and measures requested segments, independent of the OS cache.

The design is RAM limited. Join build data, local and merged maps, buffered projections, the full sort and final result may coexist. There is no spilling, compression, transaction log, network service, cost model or automatic vector instruction guarantee.
