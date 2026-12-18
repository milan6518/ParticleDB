#include "join.hpp"
#include <unordered_map>
namespace pdb {
S joinMode(const Plan &p, const Options &o) {
  if (!p.query.join)
    return "none";
  if (o.join != "auto")
    return o.join;
  auto l = p.sources[0]->rows, r = p.sources[1]->rows;
  return !l || r <= 4096 / l ? "nested" : "hash";
}
namespace {
struct NestedLoopJoin {
  size_t pos = 0;
  void build(const Column &, size_t) {}
  void begin(const Value &) { pos = 0; }
  bool match(const Column &col, size_t n, const Value &v, size_t &index) {
    while (pos < n) {
      index = pos++;
      if (col.at(index) == v)
        return true;
    }
    return false;
  }
};
struct HashJoin {
  std::unordered_map<Value, std::vector<size_t>> map;
  const std::vector<size_t> *matches = nullptr;
  size_t pos = 0;
  static Value key(const Value &v) {
    if (auto d = std::get_if<double>(&v); d && *d == 0.)
      return 0.;
    return v;
  }
  void build(const Column &col, size_t n) {
    for (size_t i = 0; i < n; i++)
      if (col.valid.get(i))
        map[key(col.at(i))].push_back(i);
  }
  void begin(const Value &v) {
    auto it = map.find(key(v));
    matches = it == map.end() ? nullptr : &it->second;
    pos = 0;
  }
  bool match(const Column &, size_t, const Value &, size_t &index) {
    if (!matches || pos == matches->size())
      return false;
    index = (*matches)[pos++];
    return true;
  }
};
template <class Algorithm> struct Join : Operator {
  using Operator::Operator;
  Algorithm algorithm;
  DataChunk built, probe;
  Schema schema;
  size_t side = 1, bkey = 0, pkey = 0, row = 0;
  Value value;
  bool exhausted = false;
  void start() override {
    auto &p = ctx->plan;
    if (p.sources[0]->rows < p.sources[1]->rows)
      side = 0;
    auto &keys = p.query.join->args;
    bkey = p.slots(side).at(keys[side].id);
    pkey = p.slots(1 - side).at(keys[1 - side].id);
    schema = p.input();
    built = DataChunk(p.input(side));
    DataChunk b;
    while (pull(b, side))
      append(built, b);
    algorithm.build(built.cols[bkey], built.rows);
  }
  bool produce(DataChunk &out) override {
    if (!built.rows || exhausted)
      return false;
    out = DataChunk(schema);
    while (out.rows < batch()) {
      if (row == probe.size()) {
        if (!pull(probe, 1 - side)) {
          exhausted = true;
          break;
        }
        row = 0;
      }
      if (null(value)) {
        value = probe.get(pkey, row);
        if (null(value)) {
          row++;
          continue;
        }
        algorithm.begin(value);
      }
      size_t index;
      if (!algorithm.match(built.cols[bkey], built.rows, value, index)) {
        value = {};
        ++row;
        continue;
      }
      size_t dest = 0;
      for (size_t s = 0; s < 2; s++) {
        auto &source = s == side ? built : probe;
        for (size_t j = 0; j < source.cols.size(); j++)
          out.cols[dest++].push(source.get(j, s == side ? index : row));
      }
      out.rows++;
    }
    return out.rows != 0;
  }
};
} // namespace
Op joinOperator(size_t i, const Plan &p, const Options &o) {
  if (joinMode(p, o) == "hash")
    return std::make_unique<Join<HashJoin>>(i);
  return std::make_unique<Join<NestedLoopJoin>>(i);
}
} // namespace pdb
