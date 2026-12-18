#pragma once
#include "engine.hpp"
#include <unordered_map>
namespace pdb {
using Key = std::vector<Value>;
struct KeyHash {
  size_t operator()(const Key &key) const {
    size_t h = 0;
    for (auto &value : key) {
      auto v = type(value) == Type::Double && std::get<double>(value) == 0
                   ? Value(0.)
                   : value;
      h ^= std::hash<Value>{}(v) + 0x9e3779b9 + (h << 6) + (h >> 2);
    }
    return h;
  }
};
struct AggregateState {
  I count = 0;
  Value value;
  void update(const Expr &, const Value &);
  void merge(const Expr &, const AggregateState &);
  Value finalize(const Expr &) const;
};
using States = std::vector<AggregateState>;
struct Groups {
  const Plan &p;
  Slots slots;
  std::unordered_map<Key, States, KeyHash> map;
  explicit Groups(const Plan &);
  void consume(const DataChunk &);
  void merge(const Groups &);
};
Op aggregateOperator(size_t, std::unique_ptr<Groups> merged = {});
} // namespace pdb
