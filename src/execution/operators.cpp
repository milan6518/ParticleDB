#include "aggregate.hpp"
#include "join.hpp"
#include "plan/optimizer.hpp"
#include <algorithm>
#include <numeric>
namespace pdb {
namespace {
struct Scan : Operator {
  using Operator::Operator;
  const Metadata *meta = nullptr;
  size_t block = 0, end = 0, cursor = 0;
  std::ifstream in;
  DataChunk buf;
  Slots slots;
  void start() override {
    auto source = node().source;
    meta = ctx->plan.sources[source];
    slots = ctx->plan.slots(source);
    block = ctx->begin;
    end = std::min(ctx->end, meta->blocks.size());
    metric().blocks_total = end - block;
    if (!slots.empty()) {
      in.open(meta->path, std::ios::binary);
      if (!in)
        fail("Cannot open table");
    }
  }
  bool produce(DataChunk &out) override {
    while (cursor == buf.rows) {
      if (block == end)
        return false;
      auto i = block++;
      auto &b = meta->blocks[i];
      if (skipBlock(ctx->plan, node().source, b)) {
        ++metric().blocks_skipped;
        continue;
      }
      buf = DataChunk{};
      buf.rows = b.rows;
      cursor = 0;
      metric().rows_scanned += b.rows;
      for (auto [column, slot] : slots) {
        auto j = column.index;
        buf.cols.push_back(meta->read(in, i, j));
        metric().bytes_read += b.parts[j].bytes;
        if (metric().columns_read.size() <= slot)
          metric().columns_read.push_back(meta->schema[j].name);
      }
    }
    auto n = std::min<size_t>(batch(), buf.rows - cursor);
    if (n == buf.rows) {
      out = std::move(buf);
      buf = DataChunk{};
      cursor = 0;
    } else {
      out = gather(buf, cursor, n);
      cursor += n;
    }
    return true;
  }
  void close() override {
    if (in.is_open())
      in.close();
  }
};
struct Filter : Operator {
  using Operator::Operator;
  Slots slots;
  void start() override {
    auto &child = ctx->plan.nodes[node().children[0]];
    slots = child.name == "Scan" ? ctx->plan.slots(child.source)
                                 : ctx->plan.slots();
  }
  bool produce(DataChunk &out) override {
    while (pull(out)) {
      for (auto &p : node().predicates) {
        auto tr = testPredicate(p, out, slots);
        std::vector<size_t> indices;
        for (size_t i = 0; i < tr.size(); i++)
          if (tr[i] == Truth::True)
            indices.push_back(out.index(i));
        out.selection = std::move(indices);
        if (!out.size())
          break;
      }
      if (out.size())
        return true;
    }
    return false;
  }
};
struct Project : Operator {
  using Operator::Operator;
  Slots slots;
  void start() override { slots = ctx->plan.slots(); }
  bool produce(DataChunk &out) override {
    DataChunk b;
    if (!pull(b))
      return false;
    out = DataChunk{};
    out.rows = b.size();
    auto &p = ctx->plan;
    if (p.grouped()) {
      for (auto i : p.projection)
        out.cols.push_back(b.cols[i]);
    } else
      for (auto &item : p.query.items)
        out.cols.push_back(evaluate(item.expr, b, slots));
    return true;
  }
};
struct Sort : Operator {
  using Operator::Operator;
  DataChunk all;
  std::vector<size_t> order;
  size_t pos = 0;
  void start() override {
    all = DataChunk(ctx->plan.output);
    DataChunk b;
    while (pull(b))
      append(all, b);
    order.resize(all.rows);
    std::iota(order.begin(), order.end(), size_t{});
    std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) {
      for (auto &o : ctx->plan.query.orders) {
        auto a = all.get(o.slot, x), d = all.get(o.slot, y);
        if (null(a) || null(d)) {
          if (null(a) != null(d))
            return null(d);
          continue;
        }
        int cmp = compare(a, d);
        if (cmp)
          return o.desc ? cmp > 0 : cmp < 0;
      }
      return false;
    });
  }
  bool produce(DataChunk &out) override {
    if (pos == all.rows)
      return false;
    auto n = std::min<size_t>(batch(), all.rows - pos);
    out = gather(all, pos, n, &order);
    pos += n;
    return true;
  }
};
struct Limit : Operator {
  using Operator::Operator;
  uint64_t remaining = 0;
  void start() override { remaining = *ctx->plan.query.limit; }
  bool produce(DataChunk &out) override {
    if (!remaining || !pull(out))
      return false;
    if (out.size() > remaining)
      out = gather(out, 0, remaining);
    remaining -= out.size();
    return true;
  }
};
} // namespace
Op makeOperator(const Plan &p, size_t i, const Options &opt) {
  auto &n = p.nodes.at(i);
  Op op;
  if (n.name == "Scan")
    op = std::make_unique<Scan>(i);
  else if (n.name == "Filter")
    op = std::make_unique<Filter>(i);
  else if (n.name == "Project")
    op = std::make_unique<Project>(i);
  else if (n.name == "Sort")
    op = std::make_unique<Sort>(i);
  else if (n.name == "Limit")
    op = std::make_unique<Limit>(i);
  else if (n.name == "Aggregate")
    op = aggregateOperator(i);
  else if (n.name == "Join")
    op = joinOperator(i, p, opt);
  else
    invalid("Unsupported operator " + n.name);
  return op;
}
Op physical(const Plan &p, size_t i, const Options &opt) {
  auto op = makeOperator(p, i, opt);
  for (auto c : p.nodes[i].children)
    op->attach(physical(p, c, opt));
  return op;
}
} // namespace pdb
