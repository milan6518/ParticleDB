#include "plan/plan.hpp"
#include <algorithm>
namespace pdb {
namespace {
bool same(const Expr &a, const Expr &b) {
  if (a.kind != b.kind || a.args.size() != b.args.size())
    return false;
  if (a.kind == Expr::Ref)
    return a.id == b.id;
  if (a.op != b.op || a.value != b.value)
    return false;
  for (size_t i = 0; i < a.args.size(); i++)
    if (!same(a.args[i], b.args[i]))
      return false;
  return true;
}
void compatible(const Expr &a, const Expr &b) {
  if (a.result != Type::Null && b.result != Type::Null &&
      (a.result == Type::Text) != (b.result == Type::Text))
    invalid("Incompatible types" + b.pos);
}
struct Binder {
  Plan &p;
  void resolve(Expr &e) {
    for (auto &a : e.args)
      resolve(a);
    if (e.kind == Expr::Literal) {
      e.result = type(e.value);
      return;
    }
    if (e.kind == Expr::Ref) {
      bool found = false;
      for (size_t i = 0; i < p.sources.size(); i++) {
        if (!e.qualifier.empty() &&
            lower(e.qualifier) != lower(p.query.sources[i].alias))
          continue;
        auto &schema = p.sources[i]->schema;
        for (size_t j = 0; j < schema.size(); j++)
          if (lower(schema[j].name) == lower(e.op)) {
            if (found)
              invalid("Ambiguous column " + dump(e) + e.pos);
            found = true;
            e.id = {i, j};
            e.result = schema[j].type;
          }
      }
      if (!found)
        invalid("Unknown column " + dump(e) + e.pos);
      return;
    }
    if (e.op == "count") {
      e.result = Type::Int;
      return;
    }
    e.result = e.args.front().result;
    if (e.op == "min" || e.op == "max")
      return;
    for (auto &a : e.args) {
      if (a.result == Type::Text)
        invalid("Expected number in " + e.op + e.pos);
      e.result = std::max(e.result, a.result);
    }
    if (e.op == "avg")
      e.result = Type::Double;
    if (e.result == Type::Null)
      e.result = Type::Int;
  }
  void expand() {
    std::map<S, int> counts;
    for (auto m : p.sources)
      for (auto &f : m->schema)
        counts[lower(f.name)]++;
    for (size_t i = 0; i < p.sources.size(); i++)
      for (auto &f : p.sources[i]->schema) {
        Expr e;
        e.kind = Expr::Ref;
        e.qualifier = p.query.sources[i].alias;
        e.op = f.name;
        p.query.items.push_back(
            {e, counts[lower(f.name)] > 1 ? dump(e) : f.name});
      }
  }
  void run(const Catalog &catalog) {
    auto &q = p.query;
    std::set<S> aliases;
    for (auto &s : q.sources) {
      if (!aliases.insert(lower(s.alias)).second)
        invalid("Duplicate source alias " + s.alias);
      p.sources.push_back(&catalog.lookup(s.name));
    }
    p.pushed.resize(p.sources.size());
    if (q.star)
      expand();
    if (q.join) {
      auto &a = q.join->args;
      resolve(a[0]);
      resolve(a[1]);
      if (a[0].id.source == a[1].id.source || a[0].result != a[1].result)
        invalid("JOIN requires matching types on opposite sides" + a[1].pos);
      if (a[0].id.source)
        std::swap(a[0], a[1]);
    }
    for (auto &pred : q.filters) {
      for (auto &e : pred.args)
        resolve(e);
      for (size_t i = 1; i < pred.args.size(); i++)
        compatible(pred.args[0], pred.args[i]);
    }
    for (auto &g : q.groups)
      resolve(g);
    std::map<S, size_t> names;
    for (auto &item : q.items) {
      auto &e = item.expr;
      resolve(e);
      S n = item.alias;
      if (n.empty())
        n = e.kind == Expr::Ref
                ? p.sources[e.id.source]->schema[e.id.index].name
                : "expr_" + std::to_string(p.output.size() + 1);
      if (!names.emplace(lower(n), p.output.size()).second)
        invalid("Duplicate output name " + n + e.pos);
      p.output.push_back({n, e.result});
      if (e.kind == Expr::Aggregate) {
        p.projection.push_back(q.groups.size() + p.aggregates.size());
        p.aggregates.push_back(e);
      } else {
        auto it = std::find_if(q.groups.begin(), q.groups.end(),
                               [&](auto &g) { return same(g, e); });
        p.projection.push_back(it - q.groups.begin());
      }
    }
    if (p.grouped())
      for (size_t i = 0; i < q.items.size(); i++) {
        auto &e = q.items[i].expr;
        if (e.kind != Expr::Aggregate && p.projection[i] == q.groups.size())
          invalid("Missing GROUP BY expression " + dump(e) + e.pos);
      }
    for (auto &o : q.orders) {
      auto it = names.find(lower(o.ref.op));
      if (o.ref.qualifier.empty() && it != names.end()) {
        o.slot = it->second;
        continue;
      }
      resolve(o.ref);
      bool found = false;
      for (size_t i = 0; i < q.items.size(); i++)
        if (same(q.items[i].expr, o.ref)) {
          o.slot = i;
          found = true;
          break;
        }
      if (!found)
        invalid("ORDER BY requires a projected column" + o.ref.pos);
    }
    p.rebuild();
  }
};
} // namespace
Plan bindQuery(Select query, const Catalog &catalog) {
  Plan p;
  p.query = std::move(query);
  Binder{p}.run(catalog);
  return p;
}
} // namespace pdb
