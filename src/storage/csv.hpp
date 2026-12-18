#pragma once
#include "particledb/data.hpp"
#include <functional>
namespace pdb {
namespace fs = std::filesystem;
struct CsvInfo {
  Schema schema;
  uint64_t rows = 0;
};
CsvInfo inspect(const fs::path &);
void streamCsv(const fs::path &, const CsvInfo &, unsigned,
               const std::function<void(DataChunk &&)> &);
} // namespace pdb
