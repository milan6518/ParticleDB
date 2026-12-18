#pragma once
#include "engine.hpp"
namespace pdb {
S joinMode(const Plan &, const Options &);
Op joinOperator(size_t, const Plan &, const Options &);
} // namespace pdb
