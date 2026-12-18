#pragma once
#include "particledb/data.hpp"
namespace pdb {
enum class TokenKind { Word, Number, String, Symbol, End };
struct Token {
  TokenKind kind;
  S text;
  size_t begin, end, line, column;
};
std::vector<Token> lex(const S &);
struct ColumnId {
  size_t source = 0, index = 0;
  auto operator<=>(const ColumnId &) const = default;
};
struct Expr {
  enum Kind { Literal, Ref, Math, Aggregate } kind = Literal;
  S op, qualifier, pos;
  Value value;
  std::vector<Expr> args;
  ColumnId id;
  Type result = Type::Null;
  unsigned depth = 1;
};
struct Predicate {
  S op;
  std::vector<Expr> args;
};
struct Item {
  Expr expr;
  S alias;
};
struct Source {
  S name, alias;
};
struct Order {
  Expr ref;
  bool desc = false;
  size_t slot = 0;
};
struct Select {
  bool star = false;
  std::vector<Item> items;
  std::vector<Source> sources;
  std::optional<Predicate> join;
  std::vector<Predicate> filters;
  std::vector<Expr> groups;
  std::vector<Order> orders;
  std::optional<uint64_t> limit;
};
struct Create {
  S table, path;
};
struct Explain {
  Select query;
  bool analyze;
};
using Statement = std::variant<Create, Select, Explain>;
Statement parse(const S &);
S dump(const Expr &);
S dump(const Statement &);
} // namespace pdb
