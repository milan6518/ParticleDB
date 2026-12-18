#include "eval.hpp"
#include <cmath>
namespace pdb {
I checked(I a, I b, char op) {
  constexpr I lo = INT64_MIN, hi = INT64_MAX;
  if (op == '+') {
    if ((b > 0 && a > hi - b) || (b < 0 && a < lo - b))
      fail("INT64 addition overflow");
    return a + b;
  }
  if (op == '-') {
    if ((b < 0 && a > hi + b) || (b > 0 && a < lo + b))
      fail("INT64 subtraction overflow");
    return a - b;
  }
  if (a > 0   ? (b > hi / a || b < lo / a)
      : a < 0 ? (b > 0 ? a < lo / b : b < 0 && a < hi / b)
              : false)
    fail("INT64 multiplication overflow");
  return a * b;
}
double finiteValue(double x) {
  if (!std::isfinite(x))
    fail("DOUBLE overflow");
  return x;
}
DataChunk gather(const DataChunk &b, size_t first, size_t n,
                 const std::vector<size_t> *order) {
  DataChunk out;
  out.rows = n;
  for (auto &c : b.cols) {
    auto &dest = out.cols.emplace_back(c.kind);
    std::visit(
        [&](auto &arr) {
          for (size_t i = first; i < first + n; i++) {
            auto k = b.index(order ? (*order)[i] : i);
            dest.add(arr[k], c.valid.get(k));
          }
        },
        c.data);
  }
  return out;
}
void append(DataChunk &out, const DataChunk &b) {
  for (size_t i = 0; i < b.cols.size(); i++) {
    auto &c = b.cols[i];
    std::visit(
        [&](auto &arr) {
          for (size_t j = 0; j < b.size(); j++) {
            size_t k = b.index(j);
            out.cols[i].add(arr[k], c.valid.get(k));
          }
        },
        c.data);
  }
  out.rows += b.size();
}
Column evaluate(const Expr &e, const DataChunk &b, const Slots &slots) {
  Column out(e.result);
  auto n = b.size();
  if (e.kind == Expr::Ref) {
    auto &c = b.cols.at(slots.at(e.id));
    if (!b.selection)
      return c;
    std::visit(
        [&](auto &arr) {
          for (auto i : *b.selection)
            out.add(arr[i], c.valid.get(i));
        },
        c.data);
    return out;
  }
  if (e.kind == Expr::Literal) {
    for (size_t i = 0; i < n; i++)
      out.push(e.value);
    return out;
  }
  auto a = evaluate(e.args[0], b, slots);
  if (e.op == "floor") {
    if (a.kind == Type::Int)
      return a;
    if (a.kind == Type::Null) {
      for (size_t i = 0; i < n; i++)
        out.push({});
      return out;
    }
    for (size_t i = 0; i < n; i++)
      out.add(std::floor(a.values<double>()[i]), a.valid.get(i));
    return out;
  }
  auto d = evaluate(e.args[1], b, slots);
  char op = e.op[0];
  std::visit(
      [&](auto &x, auto &y) {
        using X = typename std::decay_t<decltype(x)>::value_type;
        using Y = typename std::decay_t<decltype(y)>::value_type;
        if constexpr (std::is_arithmetic_v<X> && std::is_arithmetic_v<Y>) {
          for (size_t i = 0; i < n; i++) {
            bool ok = a.valid.get(i) && d.valid.get(i);
            if constexpr (std::is_same_v<X, I> && std::is_same_v<Y, I>)
              out.add(ok ? checked(x[i], y[i], op) : I{}, ok);
            else
              out.add(ok ? finiteValue(op == '+'   ? x[i] + y[i]
                                       : op == '-' ? x[i] - y[i]
                                                   : x[i] * y[i])
                         : 0.,
                      ok);
          }
        }
      },
      a.data, d.data);
  return out;
}
std::vector<Truth> testPredicate(const Predicate &p, const DataChunk &b,
                                 const Slots &slots) {
  std::vector<Column> cols;
  for (auto &e : p.args)
    cols.push_back(evaluate(e, b, slots));
  std::vector<Truth> result(b.size(), Truth::Unknown);
  for (size_t i = 0; i < b.size(); i++) {
    auto a = cols[0].at(i);
    bool match;
    if (p.op == "isnull")
      match = null(a);
    else if (p.op == "notnull")
      match = !null(a);
    else {
      if (null(a))
        continue;
      auto v = cols[1].at(i);
      if (p.op == "between") {
        auto w = cols[2].at(i);
        if ((!null(v) && compare(a, v) < 0) || (!null(w) && compare(a, w) > 0))
          match = false;
        else if (null(v) || null(w))
          continue;
        else
          match = true;
      } else {
        if (null(v))
          continue;
        int c = compare(a, v);
        match = p.op == "="    ? c == 0
                : p.op == "!=" ? c != 0
                : p.op == ">"  ? c > 0
                : p.op == "<"  ? c < 0
                : p.op == ">=" ? c >= 0
                               : c <= 0;
      }
    }
    result[i] = match ? Truth::True : Truth::False;
  }
  return result;
}
} // namespace pdb
