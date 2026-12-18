#include "aggregate.hpp"
namespace pdb {
void AggregateState::update(const Expr &e, const Value &v) {
  if (!e.args.empty() && null(v))
    return;
  count = checked(count, 1, '+');
  if (e.op == "count")
    return;
  if (e.op == "min" || e.op == "max") {
    if (null(value) || (e.op == "min" ? v < value : v > value))
      value = v;
  } else if (e.result == Type::Int)
    value = checked(null(value) ? 0 : std::get<I>(value), std::get<I>(v), '+');
  else
    value = finiteValue((null(value) ? 0 : real(value)) + real(v));
}
void AggregateState::merge(const Expr &e, const AggregateState &other) {
  if (!other.count)
    return;
  I total = checked(count, other.count, '+');
  if (e.op != "count")
    update(e, other.value);
  count = total;
}
Value AggregateState::finalize(const Expr &e) const {
  if (e.op == "count")
    return count;
  if (!count)
    return {};
  if (e.op == "avg")
    return real(value) / count;
  return value;
}
Groups::Groups(const Plan &plan) : p(plan), slots(p.slots()) {
  if (p.query.groups.empty())
    map.try_emplace(Key{}, p.aggregates.size());
}
void Groups::consume(const DataChunk &b) {
  std::vector<Column> keys;
  std::vector<std::optional<Column>> values;
  for (auto &e : p.query.groups)
    keys.push_back(evaluate(e, b, slots));
  for (auto &e : p.aggregates) {
    if (e.args.empty())
      values.emplace_back();
    else
      values.emplace_back(evaluate(e.args[0], b, slots));
  }
  Key key(keys.size());
  for (size_t i = 0; i < b.size(); i++) {
    for (size_t c = 0; c < keys.size(); c++)
      key[c] = keys[c].at(i);
    auto &states = map.try_emplace(key, p.aggregates.size()).first->second;
    for (size_t j = 0; j < states.size(); j++)
      states[j].update(p.aggregates[j], values[j] ? values[j]->at(i) : Value{});
  }
}
void Groups::merge(const Groups &other) {
  for (auto &[key, src] : other.map) {
    auto &dest = map.try_emplace(key, src.size()).first->second;
    for (size_t i = 0; i < src.size(); i++)
      dest[i].merge(p.aggregates[i], src[i]);
  }
}
namespace {
struct Aggregate : Operator {
  using Operator::Operator;
  std::unique_ptr<Groups> groups;
  decltype(Groups::map)::const_iterator cursor;
  Schema schema;
  void start() override {
    auto &p = ctx->plan;
    if (!groups) {
      groups = std::make_unique<Groups>(p);
      DataChunk b;
      while (pull(b))
        groups->consume(b);
    }
    cursor = groups->map.begin();
    for (auto &e : p.query.groups)
      schema.push_back({"", e.result});
    for (auto &e : p.aggregates)
      schema.push_back({"", e.result});
  }
  bool produce(DataChunk &out) override {
    if (cursor == groups->map.end())
      return false;
    out = DataChunk(schema);
    while (cursor != groups->map.end() && out.rows < batch()) {
      auto &[key, states] = *cursor;
      size_t k = 0;
      for (auto &v : key)
        out.cols[k++].push(v);
      for (size_t i = 0; i < states.size(); i++)
        out.cols[k++].push(states[i].finalize(ctx->plan.aggregates[i]));
      ++cursor;
      ++out.rows;
    }
    return true;
  }
};
} // namespace
Op aggregateOperator(size_t i, std::unique_ptr<Groups> merged) {
  auto op = std::make_unique<Aggregate>(i);
  op->groups = std::move(merged);
  return op;
}
} // namespace pdb
