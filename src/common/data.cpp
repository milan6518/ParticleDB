#include "particledb/data.hpp"
#include <charconv>
#include <cmath>
#include <unordered_set>
namespace pdb {
S lower(S s) {
  for (char &c : s)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  return s;
}
bool identifier(const S &s) {
  static const std::unordered_set<S> keywords = {
      "create",   "table",   "from",    "select", "as",     "where",  "join",
      "inner",    "on",      "order",   "by",     "group",  "limit",  "asc",
      "desc",     "is",      "not",     "null",   "and",    "or",     "having",
      "distinct", "between", "count",   "sum",    "min",    "max",    "avg",
      "floor",    "explain", "analyze", "true",   "false",  "outer",  "left",
      "right",    "full",    "union",   "insert", "update", "delete", "drop"};
  if (s.empty() || s.size() > 128 || keywords.contains(lower(s)))
    return false;
  for (size_t i = 0; i < s.size(); i++) {
    auto c = s[i];
    if (!(c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (i && c >= '0' && c <= '9')))
      return false;
  }
  return true;
}
bool utf8(const S &s) {
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i++];
    if (c < 128)
      continue;
    if (c < 194 || c > 244)
      return false;
    int n = c < 224 ? 1 : c < 240 ? 2 : 3;
    unsigned u = c & (127 >> (n + 1));
    for (int j = 0; j < n; j++) {
      if (i == s.size() || (s[i] & 192) != 128)
        return false;
      u = (u << 6) | (s[i++] & 63);
    }
    if ((n == 2 && u < 2048) || (n == 3 && u < 65536) ||
        (u >= 0xd800 && u <= 0xdfff) || u > 0x10ffff)
      return false;
  }
  return true;
}
// A token that does not match the decimal grammar remains text.
Value parseNumber(const S &s) {
  size_t i = s[0] == '+' || s[0] == '-';
  auto digits = [&] {
    size_t start = i;
    while (s[i] >= '0' && s[i] <= '9')
      i++;
    return i > start;
  };
  bool any = digits(), fp = false;
  if (s[i] == '.') {
    i++;
    fp = true;
    any = digits() || any;
  }
  if (!any)
    return s;
  if (s[i] == 'e' || s[i] == 'E') {
    fp = true;
    i++;
    if (s[i] == '+' || s[i] == '-')
      i++;
    if (!digits())
      return s;
  }
  if (i != s.size())
    return s;
  auto read = [&](auto v) -> Value {
    auto [ptr, ec] = std::from_chars(s.data() + (s[0] == '+'), s.data() + i, v);
    if (ec != std::errc{} || ptr != s.data() + i || !std::isfinite(v))
      fail("Number out of range");
    return v;
  };
  return fp ? read(0.0) : read(I{});
}
S display(const Value &v) {
  if (null(v))
    return "\\N";
  if (auto p = std::get_if<S>(&v))
    return *p;
  if (auto p = std::get_if<I>(&v))
    return std::to_string(*p);
  char buf[64];
  auto r = std::to_chars(buf, buf + 64, std::get<double>(v),
                         std::chars_format::general);
  return S(buf, r.ptr);
}
} // namespace pdb
