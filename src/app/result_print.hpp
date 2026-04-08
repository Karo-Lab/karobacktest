#pragma once

#include "types/types.hpp"

#include <iosfwd>

namespace app {

void print_polymarket_result(std::ostream &out,
                             const EngineTypes::BacktestResult &result);

} // namespace app
