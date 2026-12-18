#pragma once
#include "plan/plan.hpp"
namespace pdb {
enum class Truth { False, Unknown, True };
inline Truth conjunction(Truth a, Truth b) { return std::min(a, b); }
I checked(I, I, char);
double finiteValue(double);
Column evaluate(const Expr &, const DataChunk &, const Slots &);
std::vector<Truth> testPredicate(const Predicate &, const DataChunk &,
                                 const Slots &);
DataChunk gather(const DataChunk &, size_t first, size_t n,
                 const std::vector<size_t> *order = nullptr);
void append(DataChunk &, const DataChunk &);
} // namespace pdb
