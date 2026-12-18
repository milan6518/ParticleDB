#include "optimizer.hpp"
#include "execution/eval.hpp"
#include <algorithm>
namespace pdb {
namespace {
bool fold(Expr &e) {
  bool changed = false;
  for (auto &a : e.args)
    changed |= fold(a);
  if (e.kind != Expr::Math ||
      !std::all_of(e.args.begin(), e.args.end(),
                   [](auto &a) { return a.kind == Expr::Literal; }))
    return changed;
  try {
    DataChunk one;
    one.rows = 1;
    auto v = evaluate(e, one, {}).at(0);
    e.kind = Expr::Literal;
    e.args.clear();
    e.value = v;
    e.op.clear();
    e.depth = 1;
    return true;
  } catch (const DbError &) {
    return changed;
  }
}
bool simple(const Predicate &p) {
  return std::none_of(p.args.begin(), p.args.end(),
                      [](auto &a) { return a.kind == Expr::Math; });
}
bool zoneCandidate(const Predicate &p) {
  return p.args[0].kind == Expr::Ref &&
         std::all_of(p.args.begin() + 1, p.args.end(),
                     [](auto &e) { return e.kind == Expr::Literal; });
}
} // namespace
bool foldConstants(Plan &p) {
  bool changed = false;
  for (auto &i : p.query.items)
    changed |= fold(i.expr);
  for (auto &g : p.query.groups)
    changed |= fold(g);
  for (auto &a : p.aggregates)
    changed |= fold(a);
  for (auto &f : p.query.filters)
    for (auto &a : f.args)
      changed |= fold(a);
  return changed;
}
bool pushPredicates(Plan &p) {
  if (!p.query.join)
    return false;
  bool changed = false, barrier = false;
  std::vector<Predicate> remaining;
  for (auto &f : p.query.filters) {
    barrier |= !simple(f);
    std::set<size_t> sources;
    for (auto &e : f.args)
      if (e.kind == Expr::Ref)
        sources.insert(e.id.source);
    if (!barrier && sources.size() == 1) {
      p.pushed[*sources.begin()].push_back(f);
      changed = true;
    } else
      remaining.push_back(f);
  }
  p.query.filters = std::move(remaining);
  return changed;
}
bool pushProjection(Plan &p) {
  if (p.narrow || p.slots().size() == p.needed.size())
    return false;
  p.narrow = true;
  return true;
}
Plan optimize(Plan p, const Options &o) {
  if (!o.optimizer)
    return p;
  if (foldConstants(p))
    p.rules.push_back("constant folding");
  if (pushPredicates(p))
    p.rules.push_back("predicate pushdown");
  if (pushProjection(p))
    p.rules.push_back("projection pushdown");
  if (o.pruning && !p.prune) {
    for (size_t i = 0; i < p.sources.size(); i++) {
      auto &predicates = p.query.join ? p.pushed[i] : p.query.filters;
      for (auto &f : predicates) {
        if (!simple(f))
          break;
        if (zoneCandidate(f))
          p.prune = true;
      }
    }
    if (p.prune)
      p.rules.push_back("zone maps");
  }
  p.rebuild();
  return p;
}
bool impossible(const Predicate &p, const Block &b) {
  if (!zoneCandidate(p))
    return false;
  auto &s = b.parts.at(p.args[0].id.index);
  if (p.op == "isnull")
    return s.nulls == 0;
  if (p.op == "notnull")
    return s.nulls == b.rows;
  auto &value = p.args[1].value;
  if (s.nulls == b.rows || null(value))
    return true;
  if (null(s.lo))
    return false;
  int lo = compare(s.lo, value), hi = compare(s.hi, value);
  if (p.op == "=")
    return lo > 0 || hi < 0;
  if (p.op == "!=")
    return !lo && !hi;
  if (p.op == "<")
    return lo >= 0;
  if (p.op == "<=")
    return lo > 0;
  if (p.op == ">")
    return hi <= 0;
  if (p.op == ">=")
    return hi < 0;
  auto &upper = p.args[2].value;
  if (null(upper))
    return true;
  // With mixed numeric types the two bounds can round to the same DOUBLE.
  bool reversed = type(value) == type(s.lo) && type(upper) == type(s.lo) &&
                  compare(value, upper) > 0;
  return hi < 0 || compare(s.lo, upper) > 0 || reversed;
}
bool skipBlock(const Plan &p, size_t source, const Block &b) {
  if (!p.prune)
    return false;
  auto &predicates = p.query.join ? p.pushed[source] : p.query.filters;
  for (auto &f : predicates) {
    if (!simple(f))
      break;
    if (impossible(f, b))
      return true;
  }
  return false;
}
} // namespace pdb
