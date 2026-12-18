#include "execution/aggregate.hpp"
#include "execution/join.hpp"
#include "pool.hpp"
#include <algorithm>
namespace pdb {
namespace {
struct Part {
  Profile profile;
  std::unique_ptr<Groups> groups;
  std::vector<DataChunk> batches;
  std::thread::id thread;
  uint64_t duration = 0;
};
Part partition(const Plan &p, const Options &o, size_t first, size_t last,
               size_t split) {
  auto t = Clock::now();
  Part part;
  part.profile.nodes.resize(p.nodes.size());
  part.thread = std::this_thread::get_id();
  Context ctx{p, o, part.profile, first, last};
  auto op = physical(p, p.grouped() ? p.nodes[split].children[0] : split, o);
  op->open(ctx);
  DataChunk b;
  if (p.grouped()) {
    part.groups = std::make_unique<Groups>(p);
    auto &metrics = part.profile.nodes[split];
    while (op->next(b)) {
      metrics.rows_in += b.size();
      part.groups->consume(b);
    }
    metrics.time_ns = elapsed(t);
  } else
    while (op->next(b))
      part.batches.push_back(std::move(b));
  op->close();
  part.duration = elapsed(t);
  return part;
}
void combine(Metrics &m, const Metrics &other) {
  m.rows_in += other.rows_in;
  m.rows_out += other.rows_out;
  m.batches += other.batches;
  m.time_ns += other.time_ns;
  m.blocks_total += other.blocks_total;
  m.blocks_skipped += other.blocks_skipped;
  m.rows_scanned += other.rows_scanned;
  m.bytes_read += other.bytes_read;
  if (m.columns_read.empty())
    m.columns_read = other.columns_read;
}
struct Buffered : Operator {
  using Operator::Operator;
  std::vector<DataChunk> batches;
  size_t pos = 0;
  bool produce(DataChunk &out) override {
    if (pos == batches.size())
      return false;
    out = std::move(batches[pos++]);
    return true;
  }
};
Op parallelRoot(const Plan &p, const Options &o, Pool &pool, Profile &profile,
                size_t count) {
  size_t split = 0;
  while (p.nodes[split].name != (p.grouped() ? "Aggregate" : "Project"))
    split++;
  size_t blocks = p.sources[0]->blocks.size();
  std::vector<std::future<Part>> futures;
  futures.reserve(count);
  std::vector<Part> parts(count);
  std::exception_ptr error;
  try {
    for (size_t i = 0; i < count; i++) {
      size_t first = i * blocks / count, last = (i + 1) * blocks / count;
      futures.push_back(pool.submit([&, first, last, split] {
        return partition(p, o, first, last, split);
      }));
    }
  } catch (...) {
    error = std::current_exception();
  }
  // Every accepted task borrows the plan. Drain all futures before unwinding.
  for (size_t i = 0; i < futures.size(); i++) {
    try {
      parts[i] = futures[i].get();
    } catch (...) {
      if (!error)
        error = std::current_exception();
    }
  }
  if (error)
    std::rethrow_exception(error);
  std::set<std::thread::id> ids;
  auto output = std::make_unique<Buffered>(split);
  std::unique_ptr<Groups> merged;
  if (p.grouped())
    merged = std::make_unique<Groups>(p);
  for (auto &part : parts) {
    ids.insert(part.thread);
    profile.worker_ns += part.duration;
    for (size_t i = 0; i <= split; i++)
      combine(profile.nodes[i], part.profile.nodes[i]);
    if (merged) {
      auto begin = Clock::now();
      merged->merge(*part.groups);
      profile.nodes[split].time_ns += elapsed(begin);
    } else
      for (auto &b : part.batches)
        output->batches.push_back(std::move(b));
  }
  profile.partitions = count;
  profile.workers = ids.size();
  Op op;
  if (merged)
    op = aggregateOperator(split, std::move(merged));
  else {
    // Project was executed on workers. Replaying its batches is not another
    // projection.
    output->replay = true;
    op = std::move(output);
  }
  for (size_t i = split + 1; i < p.nodes.size(); i++) {
    auto parent = makeOperator(p, i, o);
    parent->attach(std::move(op));
    op = std::move(parent);
  }
  return op;
}
} // namespace
Profile runPlan(const Plan &p, const Options &o, QueryResult &r, Pool *pool) {
  Profile profile;
  profile.nodes.resize(p.nodes.size());
  if (p.query.limit && *p.query.limit == 0) {
    // Binding has already established the output schema. No input is demanded.
    profile.serial_reason = "LIMIT 0";
    for (size_t i = 0; i < p.nodes.size(); ++i)
      if (p.nodes[i].name == "Scan")
        profile.nodes[i].blocks_total = p.sources[p.nodes[i].source]->blocks.size();
    return profile;
  }
  size_t count = std::min<size_t>(o.threads, p.sources[0]->blocks.size());
  Op op;
  if (pool && !p.query.join && count > 1)
    op = parallelRoot(p, o, *pool, profile, count);
  else {
    profile.serial_reason = p.query.join     ? "serial join"
                            : o.threads == 1 ? "one thread requested"
                            : count < 2      ? "fewer than two blocks"
                                             : "no pool";
    profile.partitions = count || p.query.join ? 1 : 0;
    profile.workers = profile.partitions;
    op = physical(p, p.nodes.size() - 1, o);
  }
  Context ctx{p, o, profile};
  op->open(ctx);
  DataChunk b;
  while (op->next(b))
    r.chunks.push_back(std::move(b));
  op->close();
  return profile;
}
} // namespace pdb
