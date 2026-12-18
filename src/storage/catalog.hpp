#pragma once
#include "csv.hpp"
#include <fstream>
#include <map>
namespace pdb {
struct Segment {
  uint64_t offset = 0, bytes = 0;
  uint32_t nulls = 0;
  Value lo, hi;
};
struct Block {
  uint32_t rows;
  std::vector<Segment> parts;
};
struct Metadata : CsvInfo {
  fs::path path;
  unsigned capacity = 0;
  std::vector<Block> blocks;
  explicit Metadata(const fs::path &);
  Column read(std::ifstream &, size_t block, size_t col) const;
  void verify() const;
};
struct Catalog {
  fs::path dir;
  std::map<S, Metadata> tables;
  explicit Catalog(fs::path);
  const Metadata &create(const S &, const fs::path &, unsigned);
  const Metadata &lookup(const S &) const;
};
} // namespace pdb
