#pragma once
#include "eval.hpp"
#include "particledb/database.hpp"
#include "particledb/profile.hpp"
#include <chrono>
namespace pdb {
using Clock = std::chrono::steady_clock;
inline uint64_t elapsed(Clock::time_point t) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t)
      .count();
}
struct Context {
  const Plan &plan;
  const Options &options;
  Profile &profile;
  size_t begin = 0, end = SIZE_MAX;
};
class Operator {
protected:
  size_t id;
  Context *ctx = nullptr;
  std::vector<std::unique_ptr<Operator>> children;
  Metrics &metric() { return ctx->profile.nodes[id]; }
  const Node &node() const { return ctx->plan.nodes[id]; }
  unsigned batch() const { return ctx->options.batch_rows; }
  bool pull(DataChunk &out, size_t child = 0) {
    if (!children[child]->next(out))
      return false;
    metric().rows_in += out.size();
    return true;
  }
  virtual void start() {}
  virtual bool produce(DataChunk &) = 0;

public:
  bool replay = false;
  explicit Operator(size_t index) : id(index) {}
  virtual ~Operator() = default;
  void attach(std::unique_ptr<Operator> op) {
    children.push_back(std::move(op));
  }
  void open(Context &c) {
    ctx = &c;
    if (replay)
      return;
    auto t = Clock::now();
    for (auto &child : children)
      child->open(c);
    start();
    metric().time_ns += elapsed(t);
  }
  bool next(DataChunk &out) {
    if (replay)
      return produce(out);
    auto t = Clock::now();
    bool ok = produce(out);
    if (ok) {
      if (!out.size())
        throw DbError(Error::Internal, "Empty batch");
      metric().rows_out += out.size();
      metric().batches++;
    }
    metric().time_ns += elapsed(t);
    return ok;
  }
  virtual void close() {
    for (auto &child : children)
      child->close();
  }
};
using Op = std::unique_ptr<Operator>;
Op physical(const Plan &, size_t, const Options &);
Op makeOperator(const Plan &, size_t, const Options &);
Profile runPlan(const Plan &, const Options &, QueryResult &, Pool * = nullptr);
} // namespace pdb
