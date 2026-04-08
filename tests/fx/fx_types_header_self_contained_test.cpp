#include "engines/fx/types/types.hpp"

#include <cassert>

namespace {

void test_fx_types_are_constructible() {
  fx::FxBar bar{};
  fx::FxOrder order{};
  fx::FxFill fill{};
  fx::FxPosition position{};
  fx::FxMarketState market_state{};
  fx::FxBacktestResult result{};

  assert(bar.datetime == 0U);
  assert(order.qty == 0.0);
  assert(fill.qty == 0.0);
  assert(position.quantity == 0.0);
  assert(market_state.symbol.empty());
  assert(result.symbol.empty());
}

} // namespace

int main() {
  test_fx_types_are_constructible();
  return 0;
}
