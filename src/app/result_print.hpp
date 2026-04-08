#pragma once

#include <iosfwd>

namespace EngineTypes {
struct BacktestResult;
}

namespace app {

void print_polymarket_result(std::ostream &out,
                             const EngineTypes::BacktestResult &result);

} // namespace app
