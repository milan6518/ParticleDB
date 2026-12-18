#pragma once
#include "plan.hpp"
namespace pdb {
bool foldConstants(Plan &);
bool pushPredicates(Plan &);
bool pushProjection(Plan &);
Plan optimize(Plan, const Options &);
bool impossible(const Predicate &, const Block &);
bool skipBlock(const Plan &, size_t, const Block &);
} // namespace pdb
