#include "particledb/options.hpp"
#include <charconv>
namespace pdb {
unsigned positive(const std::string &s, unsigned max) {
  unsigned n;
  auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
  if (ec != std::errc{} || p != s.data() + s.size() || !n || n > max)
    invalid("Expected an integer in [1, " + std::to_string(max) + "]");
  return n;
}
void Options::validate() const {
  if (db.empty() || !threads || threads > 256 || !batch_rows ||
      batch_rows > 1048576 || !block_rows || block_rows > 1048576 ||
      (join != "auto" && join != "hash" && join != "nested"))
    invalid("Invalid database options");
}
} // namespace pdb
