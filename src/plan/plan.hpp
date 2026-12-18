#pragma once
#include "sql/ast.hpp"
#include "storage/catalog.hpp"
#include <set>
namespace pdb {
using Slots = std::map<ColumnId, size_t>;
struct Node {
  S name;
  std::vector<size_t> children;
  std::set<ColumnId> required;
  size_t source = 0;
  std::vector<Predicate> predicates;
};
struct Plan {
  Select query;
  std::vector<const Metadata *> sources;
  Schema output;
  std::set<ColumnId> needed;
  std::vector<Expr> aggregates;
  std::vector<size_t> projection;
  std::vector<Node> nodes;
  std::vector<S> rules;
  bool narrow = false, prune = false;
  std::vector<std::vector<Predicate>> pushed;
  bool grouped() const { return !query.groups.empty() || !aggregates.empty(); }
  Slots slots(std::optional<size_t> only = {}) const;
  Schema input(std::optional<size_t> only = {}) const;
  void rebuild();
};
Plan bindQuery(Select, const Catalog &);
S describe(const Plan &);
} // namespace pdb
