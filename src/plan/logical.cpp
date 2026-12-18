#include "plan.hpp"
namespace pdb {
namespace {
void referenced(const Expr &expr, std::set<ColumnId> &ids) {
  if (expr.kind == Expr::Ref)
    ids.insert(expr.id);
  for (auto &child : expr.args)
    referenced(child, ids);
}
} // namespace
Slots Plan::slots(std::optional<size_t> only) const {
  Slots map;
  for (size_t i = 0; i < sources.size(); i++)
    if (!only || i == *only)
      for (size_t j = 0; j < sources[i]->schema.size(); j++) {
        ColumnId id{i, j};
        if (!narrow || needed.contains(id))
          map.emplace(id, map.size());
      }
  return map;
}
Schema Plan::input(std::optional<size_t> only) const {
  Schema s;
  for (auto [id, slot] : slots(only))
    s.push_back(sources[id.source]->schema[id.index]);
  return s;
}
void Plan::rebuild() {
  nodes.clear();
  std::vector<size_t> roots;
  auto append = [&](S label, std::vector<size_t> children, size_t source = 0,
                    std::vector<Predicate> filters = {}) {
    Node n{label, std::move(children), {}, source, std::move(filters)};
    nodes.push_back(std::move(n));
    return nodes.size() - 1;
  };
  for (size_t i = 0; i < sources.size(); i++) {
    auto scan = append("Scan", {}, i);
    if (!pushed[i].empty())
      scan = append("Filter", {scan}, i, pushed[i]);
    roots.push_back(scan);
  }
  size_t root = query.join ? append("Join", roots) : roots[0];
  if (!query.filters.empty())
    root = append("Filter", {root}, 0, query.filters);
  if (grouped())
    root = append("Aggregate", {root});
  root = append("Project", {root});
  if (!query.orders.empty())
    root = append("Sort", {root});
  if (query.limit)
    append("Limit", {root});
  // Each operator adds its own inputs to the columns requested by its parent.
  for (size_t i = nodes.size(); i-- > 0;) {
    auto &n = nodes[i];
    if (n.name == "Project")
      for (auto &item : query.items)
        referenced(item.expr, n.required);
    if (n.name == "Aggregate")
      for (auto &group : query.groups)
        referenced(group, n.required);
    for (auto &f : n.predicates)
      for (auto &e : f.args)
        referenced(e, n.required);
    if (n.name == "Join")
      for (auto &e : query.join->args)
        referenced(e, n.required);
    for (auto child : n.children)
      for (auto id : n.required) {
        if (n.name != "Join" || id.source == nodes[child].source)
          nodes[child].required.insert(id);
      }
  }
  needed.clear();
  for (auto &n : nodes)
    if (n.name == "Scan")
      needed.insert(n.required.begin(), n.required.end());
}
S describe(const Plan &p) {
  S s;
  for (size_t i = 0; i < p.nodes.size(); i++) {
    auto &n = p.nodes[i];
    s += std::to_string(i) + " " + n.name;
    if (n.name == "Scan")
      s += " " + p.query.sources[n.source].alias;
    for (auto c : n.children)
      s += " <- " + std::to_string(c);
    s += "\n";
  }
  for (auto &r : p.rules)
    s += "Rule " + r + "\n";
  return s;
}
} // namespace pdb
