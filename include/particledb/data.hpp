#pragma once
#include "options.hpp"
#include <algorithm>
#include <compare>
#include <cstdint>
#include <optional>
#include <type_traits>
#include <variant>
#include <vector>
namespace pdb {
using I = int64_t;
using S = std::string;
using Value = std::variant<std::monostate, I, double, S>;
enum class LogicalType { Null, Int, Double, Text };
using Type = LogicalType;
inline bool null(const Value &v) { return v.index() == 0; }
inline Type type(const Value &v) { return Type(v.index()); }
inline const char *name(Type t) {
  constexpr const char *names[] = {"NULL", "INT64", "DOUBLE", "TEXT"};
  return names[int(t)];
}
struct Field {
  S name;
  Type type;
  bool operator==(const Field &) const = default;
};
using Schema = std::vector<Field>;
struct ValidityMask {
  std::vector<uint64_t> words;
  void push(size_t i, bool valid) {
    if (i % 64 == 0)
      words.push_back(0);
    if (valid)
      words.back() |= uint64_t(1) << (i % 64);
  }
  bool get(size_t i) const { return (words[i / 64] >> (i % 64)) & 1; }
};
struct Column {
  Type kind;
  std::variant<std::vector<I>, std::vector<double>, std::vector<S>> data;
  ValidityMask valid;
  explicit Column(Type t) : kind(t) {
    if (t == Type::Double)
      data.emplace<1>();
    if (t == Type::Text)
      data.emplace<2>();
  }
  template <class T> auto &values() const {
    return std::get<std::vector<T>>(data);
  }
  template <class T> void add(T v, bool known = true) {
    auto &a = std::get<std::vector<T>>(data);
    valid.push(a.size(), known);
    a.push_back(std::move(v));
  }
  void push(const Value &v) {
    std::visit(
        [&](auto &a) {
          using T = typename std::decay_t<decltype(a)>::value_type;
          add(null(v) ? T{} : std::get<T>(v), !null(v));
        },
        data);
  }
  Value at(size_t i) const {
    if (!valid.get(i))
      return {};
    return std::visit([i](auto &a) -> Value { return a[i]; }, data);
  }
};
struct DataChunk {
  std::vector<Column> cols;
  size_t rows = 0;
  std::optional<std::vector<size_t>> selection;
  DataChunk() = default;
  explicit DataChunk(const Schema &s) {
    for (auto &f : s)
      cols.emplace_back(f.type);
  }
  size_t size() const { return selection ? selection->size() : rows; }
  size_t index(size_t i) const { return selection ? (*selection)[i] : i; }
  Value get(size_t c, size_t i) const { return cols[c].at(index(i)); }
};
struct Table {
  Schema schema;
  std::vector<DataChunk> chunks;
};
S lower(S);
bool identifier(const S &);
bool utf8(const S &);
Value parseNumber(const S &);
S display(const Value &);
inline double real(const Value &v) {
  return type(v) == Type::Int ? double(std::get<I>(v)) : std::get<double>(v);
}
inline int compare(const Value &a, const Value &b) {
  if (a.index() == b.index())
    return (a > b) - (a < b);
  return (real(a) > real(b)) - (real(a) < real(b));
}
} // namespace pdb
