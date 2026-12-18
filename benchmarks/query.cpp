#include "particledb/database.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
using namespace pdb;
namespace {
uint64_t digest(const QueryResult &r) {
  uint64_t h = 14695981039346656037ull;
  auto add = [&](unsigned char byte) { h = (h ^ byte) * 1099511628211ull; };
  for (auto &chunk : r.chunks)
    for (size_t i = 0; i < chunk.size(); i++)
      for (size_t j = 0; j < chunk.cols.size(); j++) {
        auto v = chunk.get(j, i);
        auto text = display(v);
        add(v.index());
        for (unsigned k = 0; k < 8; k++)
          add(uint64_t(text.size()) >> (k * 8));
        for (unsigned char c : text)
          add(c);
      }
  return h;
}
} // namespace
int main(int argc, char **argv) try {
  Options options;
  unsigned warmup = 2, repeats = 7;
  S file;
  std::set<S> seen;
  for (int i = 1; i < argc; i++) {
    S k = argv[i];
    if (!seen.insert(k).second)
      invalid("Repeated " + k);
    if (k == "--no-pruning") {
      options.pruning = false;
      continue;
    }
    if (++i == argc)
      invalid("Missing value for " + k);
    S v = argv[i];
    if (k == "--db")
      options.db = v;
    else if (k == "--file")
      file = v;
    else if (k == "--threads")
      options.threads = positive(v, 256);
    else if (k == "--batch-rows")
      options.batch_rows = positive(v, 1048576);
    else if (k == "--join")
      options.join = v;
    else if (k == "--warmup")
      warmup = v == "0" ? 0 : positive(v, 100000);
    else if (k == "--repeats")
      repeats = positive(v, 100000);
    else
      invalid("Unknown option " + k);
  }
  std::ifstream input(file);
  if (!input)
    fail("Cannot open SQL");
  S sql((std::istreambuf_iterator<char>(input)), {});
  if (lower(sql.substr(sql.find_first_not_of(" \t\n\r"), 6)) != "select")
    invalid("Expected SELECT");
  Database db(options);
  uint64_t hash = 0;
  size_t rows = 0;
  std::vector<int64_t> times;
  for (unsigned i = 0; i < warmup + repeats; i++) {
    auto start = std::chrono::steady_clock::now();
    auto result = db.execute(sql);
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now() - start)
                  .count();
    auto d = digest(result);
    if (i && (rows != result.size() || hash != d))
      fail("Unstable result digest. Use deterministic ordering");
    hash = d;
    rows = result.size();
    if (i >= warmup)
      times.push_back(ns);
  }
  std::cout << "{\"rows\":" << rows << ",\"digest\":\"" << hash
            << "\",\"times_ns\":[";
  for (size_t i = 0; i < times.size(); i++)
    std::cout << (i ? "," : "") << times[i];
  std::cout << "]}\n";
} catch (const DbError &e) {
  std::cerr << e.what() << "\n";
  return int(e.category);
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
