#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
namespace pdb {
enum class Error { Internal = 1, Sql = 2, Data = 3 };
struct DbError : std::runtime_error {
  Error category;
  DbError(Error c, const std::string &msg)
      : std::runtime_error(msg), category(c) {}
};
[[noreturn]] inline void invalid(const std::string &s) {
  throw DbError(Error::Sql, s);
}
[[noreturn]] inline void fail(const std::string &s) {
  throw DbError(Error::Data, s);
}
struct Options {
  std::filesystem::path db = "./pdb_data";
  unsigned threads = 1, batch_rows = 1024, block_rows = 8192;
  bool optimizer = true, pruning = true;
  std::string join = "auto";
  void validate() const;
};
unsigned positive(const std::string &s, unsigned max);
} // namespace pdb
