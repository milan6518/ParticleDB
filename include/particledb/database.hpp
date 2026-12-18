#pragma once
#include "data.hpp"
#include <memory>
namespace pdb {
struct Profile;
struct QueryResult : Table {
  std::shared_ptr<Profile> profile;
  S created;
  uint64_t imported = 0;
  size_t size() const {
    size_t n = 0;
    for (auto &c : chunks)
      n += c.size();
    return n;
  }
};
struct Catalog;
class Pool;
class Database {
  Options options;
  std::unique_ptr<Catalog> catalog;
  std::unique_ptr<Pool> pool;

public:
  explicit Database(Options = {});
  ~Database();
  QueryResult execute(const S &sql);
  std::vector<S> tables() const;
  Schema schema(const S &) const;
};
S json(const S &);
} // namespace pdb
