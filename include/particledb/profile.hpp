#pragma once
#include "data.hpp"
namespace pdb {
struct Metrics {
  size_t id = 0;
  S name, parameters;
  std::vector<size_t> children;
  std::vector<S> columns, columns_read;
  uint64_t rows_in = 0, rows_out = 0, batches = 0, time_ns = 0;
  uint64_t blocks_total = 0, blocks_skipped = 0, rows_scanned = 0,
           bytes_read = 0;
};
struct Profile {
  bool analyzed = false;
  std::vector<Metrics> nodes;
  std::vector<S> rules;
  size_t partitions = 0, workers = 0;
  S serial_reason, join;
  uint64_t planning_ns = 0, execution_ns = 0, worker_ns = 0;
  S toJson() const;
  S text() const;
};
} // namespace pdb
