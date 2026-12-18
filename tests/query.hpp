#pragma once
#include "particledb/database.hpp"
#include "plan/plan.hpp"
#include "support.hpp"
inline S query(int i) {
  std::ifstream f("examples/q" + std::to_string(i) + ".sql");
  return S(std::istreambuf_iterator<char>(f), {});
}
struct Demo : Temp {
  Catalog cat{dir};
  Demo() {
    cat.create("events", "examples/events.csv", 2);
    cat.create("detectors", "examples/detectors.csv", 2);
  }
  Options opts() const {
    Options o;
    o.db = dir;
    return o;
  }
  Plan plan(const S &q) { return bindQuery(std::get<Select>(parse(q)), cat); }
};
using Row = std::vector<Value>;
using Rows = std::vector<Row>;
inline Rows rows(const QueryResult &result) {
  Rows out;
  for (auto &b : result.chunks)
    for (size_t i = 0; i < b.size(); i++) {
      Row r;
      for (size_t c = 0; c < b.cols.size(); c++)
        r.push_back(b.get(c, i));
      out.push_back(std::move(r));
    }
  return out;
}
