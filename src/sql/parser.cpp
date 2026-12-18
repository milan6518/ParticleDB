#include "ast.hpp"
#include <algorithm>
#include <charconv>
namespace pdb {
namespace {
bool digit(char c) { return c >= '0' && c <= '9'; }
bool alpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
S place(size_t l, size_t c) {
  return " at " + std::to_string(l) + ":" + std::to_string(c);
}
} // namespace
std::vector<Token> lex(const S &sql) {
  if (sql.size() > 1048576 || !utf8(sql))
    invalid("SQL exceeds 1 MiB or contains invalid UTF-8");
  std::vector<Token> out;
  size_t i = 0, l = 1, c = 1;
  auto pop = [&]() {
    char x = sql[i++];
    if (x == '\n') {
      l++;
      c = 1;
    } else
      c++;
    return x;
  };
  while (i < sql.size()) {
    char ch = sql[i];
    if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
      pop();
      continue;
    }
    size_t start = i, line = l, col = c;
    auto add = [&](TokenKind k) {
      out.push_back({k, sql.substr(start, i - start), start, i, line, col});
    };
    if (alpha(ch)) {
      while (alpha(sql[i]) || digit(sql[i]))
        pop();
      add(TokenKind::Word);
    } else if (digit(ch) || (ch == '.' && digit(sql[i + 1]))) {
      while (digit(sql[i]))
        pop();
      if (sql[i] == '.') {
        pop();
        while (digit(sql[i]))
          pop();
      }
      if (sql[i] == 'E' || sql[i] == 'e') {
        pop();
        if (sql[i] == '+' || sql[i] == '-')
          pop();
        if (!digit(sql[i]))
          invalid("Missing exponent" + place(l, c));
        while (digit(sql[i]))
          pop();
      }
      add(TokenKind::Number);
    } else if (ch == '\'') {
      pop();
      S s;
      for (;;) {
        if (i == sql.size())
          invalid("Unclosed string" + place(line, col));
        char x = pop();
        if (x == '\'') {
          if (sql[i] != '\'')
            break;
          pop();
        }
        s += x;
      }
      out.push_back({TokenKind::String, std::move(s), start, i, line, col});
    } else {
      if (S(".,;()=<>!+-*").find(ch) == S::npos)
        invalid("Unexpected character" + place(l, c));
      pop();
      if (((ch == '!' || ch == '>' || ch == '<') && sql[i] == '=') ||
          (ch == '<' && sql[i] == '>'))
        pop();
      add(TokenKind::Symbol);
    }
    if (out.size() > 100000)
      invalid("Too many SQL tokens" + place(l, c));
  }
  out.push_back({TokenKind::End, "", i, i, l, c});
  return out;
}
namespace {
struct Parser {
  std::vector<Token> t;
  size_t i = 0;
  S pos() const { return place(t[i].line, t[i].column); }
  [[noreturn]] void error(S s) const { invalid(s + pos()); }
  bool is(const S &s) const {
    return (t[i].kind == TokenKind::Word || t[i].kind == TokenKind::Symbol) &&
           lower(t[i].text) == s;
  }
  bool take(const S &s) {
    if (!is(s))
      return false;
    i++;
    return true;
  }
  void want(const S &s) {
    if (!take(s))
      error("Expected " + s);
  }
  S id() {
    if (t[i].kind != TokenKind::Word || !identifier(t[i].text))
      error("Expected non-reserved identifier");
    return t[i++].text;
  }
  Expr ref() {
    Expr e;
    e.kind = Expr::Ref;
    e.pos = pos();
    e.op = id();
    if (take(".")) {
      e.qualifier = e.op;
      e.op = id();
    }
    return e;
  }
  Expr expr(unsigned depth = 0, int minPrec = 1) {
    if (depth >= 96)
      error("Expression nesting too deep");
    Expr a;
    a.pos = pos();
    if (take("(")) {
      a = expr(depth + 1);
      want(")");
    } else if (take("floor")) {
      want("(");
      a.kind = Expr::Math;
      a.op = "floor";
      a.args.push_back(expr(depth + 1));
      a.depth = a.args[0].depth + 1;
      want(")");
    } else if (take("null")) {
    } else if (t[i].kind == TokenKind::String)
      a.value = t[i++].text;
    else if (is("+") || is("-") || t[i].kind == TokenKind::Number) {
      S sign;
      if (is("+") || is("-"))
        sign = t[i++].text;
      if (t[i].kind != TokenKind::Number)
        error("Expected number");
      try {
        a.value = parseNumber(sign + t[i].text);
      } catch (const DbError &) {
        error("Number out of range");
      }
      i++;
    } else
      a = ref();
    for (;;) {
      int prec = is("*") ? 2 : (is("+") || is("-")) ? 1 : 0;
      if (prec < minPrec)
        break;
      Expr b;
      b.kind = Expr::Math;
      b.pos = pos();
      b.op = t[i++].text;
      b.args.push_back(std::move(a));
      b.args.push_back(expr(depth + 1, prec + 1));
      b.depth = 1 + std::max(b.args[0].depth, b.args[1].depth);
      a = std::move(b);
      if (a.depth > 96)
        error("Expression too deep");
    }
    if (a.depth > 96)
      error("Expression too deep");
    return a;
  }
  Item item() {
    Expr a;
    if (is("sum") || is("count") || is("avg") || is("min") || is("max")) {
      a.kind = Expr::Aggregate;
      a.pos = pos();
      a.op = lower(t[i++].text);
      want("(");
      if (a.op != "count" || !take("*"))
        a.args.push_back(expr());
      want(")");
    } else
      a = expr();
    return {std::move(a), take("as") ? id() : ""};
  }
  Source source() {
    S n = id();
    return {n, take("as") ? id() : n};
  }
  Predicate predicate() {
    Predicate p;
    p.args.push_back(expr());
    if (take("between")) {
      p.op = "between";
      p.args.push_back(expr());
      want("and");
      p.args.push_back(expr());
    } else if (take("is")) {
      p.op = take("not") ? "notnull" : "isnull";
      want("null");
    } else {
      if (!(is("=") || is("!=") || is("<>") || is("<") || is(">") || is("<=") ||
            is(">=")))
        error("Expected comparison");
      p.op = t[i++].text;
      if (p.op == "<>")
        p.op = "!=";
      p.args.push_back(expr());
    }
    return p;
  }
  Select select() {
    want("select");
    Select s;
    s.star = take("*");
    if (!s.star)
      do {
        s.items.push_back(item());
      } while (take(","));
    want("from");
    s.sources.push_back(source());
    if (is("inner") || is("join")) {
      take("inner");
      want("join");
      s.sources.push_back(source());
      want("on");
      auto a = ref();
      want("=");
      s.join = Predicate{"=", {a, ref()}};
    }
    if (take("where"))
      do {
        s.filters.push_back(predicate());
      } while (take("and"));
    if (take("group")) {
      want("by");
      do {
        s.groups.push_back(expr());
      } while (take(","));
    }
    if (take("order")) {
      want("by");
      do {
        Order o;
        o.ref = ref();
        o.desc = take("desc");
        if (!o.desc)
          take("asc");
        s.orders.push_back(o);
      } while (take(","));
    }
    if (take("limit")) {
      auto &n = t[i].text;
      uint64_t k;
      auto [end, ec] = std::from_chars(n.data(), n.data() + n.size(), k);
      if (t[i].kind != TokenKind::Number || ec != std::errc{} ||
          end != n.data() + n.size())
        error("Invalid LIMIT");
      s.limit = k;
      i++;
    }
    return s;
  }
  Statement run() {
    Statement st;
    if (take("create")) {
      want("table");
      auto name = id();
      want("from");
      if (t[i].kind != TokenKind::String)
        error("Expected CSV path");
      if (t[i].text.find('\0') != S::npos)
        error("NUL in path");
      st = Create{name, t[i++].text};
    } else if (take("explain")) {
      bool a = take("analyze");
      st = Explain{select(), a};
    } else
      st = select();
    take(";");
    if (t[i].kind != TokenKind::End)
      error("Unexpected token " + t[i].text);
    return st;
  }
};
S quote(const S &s) {
  S r = "'";
  for (char c : s) {
    r += c;
    if (c == '\'')
      r += c;
  }
  return r + "'";
}
} // namespace
Statement parse(const S &s) { return Parser{lex(s)}.run(); }
S dump(const Expr &e) {
  if (e.kind == Expr::Ref)
    return (e.qualifier.empty() ? "" : e.qualifier + ".") + e.op;
  if (e.kind == Expr::Literal)
    return null(e.value)                 ? "NULL"
           : type(e.value) == Type::Text ? quote(display(e.value))
                                         : display(e.value);
  S s = "(" + e.op;
  for (auto &a : e.args)
    s += " " + dump(a);
  return s + (e.args.empty() ? " *" : "") + ")";
}
S dump(const Statement &st) {
  if (auto c = std::get_if<Create>(&st))
    return "(create " + c->table + " " + quote(c->path) + ")";
  if (auto x = std::get_if<Explain>(&st))
    return S(x->analyze ? "(analyze " : "(explain ") + dump(x->query) + ")";
  auto &q = std::get<Select>(st);
  S s = q.star ? "(select *" : "(select";
  for (auto &a : q.items)
    s += " (" + dump(a.expr) + " as " + a.alias + ")";
  for (auto &a : q.sources)
    s += " (source " + a.name + " " + a.alias + ")";
  auto pred = [&](const Predicate &p) {
    s += " (" + p.op;
    for (auto &e : p.args)
      s += " " + dump(e);
    s += ")";
  };
  if (q.join)
    pred(*q.join);
  for (auto &p : q.filters)
    pred(p);
  for (auto &e : q.groups)
    s += " (group " + dump(e) + ")";
  for (auto &o : q.orders)
    s += " (order " + dump(o.ref) + (o.desc ? " desc)" : " asc)");
  if (q.limit)
    s += " (limit " + std::to_string(*q.limit) + ")";
  return s + ")";
}
} // namespace pdb
