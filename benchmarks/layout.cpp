#include <benchmark/benchmark.h>
#include <stdexcept>
#include <vector>
namespace {
struct Row {
  double mass, energy, px, py, pz, weight;
};
struct Input {
  std::vector<Row> rows;
  std::vector<double> column;
  explicit Input(size_t n) {
    rows.reserve(n);
    column.reserve(n);
    for (size_t i = 0; i < n; i++) {
      double m = double(i % 1024) / 8.;
      rows.push_back({m, m * 2, 1, 2, 3, 1});
      column.push_back(m);
    }
    if (sumRows() != sumColumn())
      throw std::logic_error("Layout sum mismatch");
  }
  double sumRows() const {
    double s = 0;
    for (auto &r : rows)
      s += r.mass;
    return s;
  }
  double sumColumn() const {
    double s = 0;
    for (auto v : column)
      s += v;
    return s;
  }
};
template <bool column> void scan(benchmark::State &state) {
  Input input(state.range(0));
  for (int i = 0; i < 2; i++) {
    benchmark::ClobberMemory();
    auto warmup = column ? input.sumColumn() : input.sumRows();
    benchmark::DoNotOptimize(warmup);
  }
  for (auto _ : state) {
    benchmark::ClobberMemory();
    auto sum = column ? input.sumColumn() : input.sumRows();
    benchmark::DoNotOptimize(sum);
  }
  state.SetItemsProcessed(state.iterations() * state.range(0));
}
BENCHMARK_TEMPLATE(scan, false)->Arg(100000)->Arg(1000000);
BENCHMARK_TEMPLATE(scan, true)->Arg(100000)->Arg(1000000);
} // namespace
BENCHMARK_MAIN();
