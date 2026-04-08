#include "strategies/fx/strategy.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct CaptureStrategy final : fx::IFxStrategy {
  void reset() override { calls = 0; }

  void on_closed_bar(const fx::FxBar &bar, fx::FxMarketState &state,
                     std::vector<fx::FxOrder> &out_orders) override {
    ++calls;
    state.equity = bar.close;
    state.position.quantity += 1.0;
    out_orders.push_back(fx::FxOrder{
        .symbol = "EURUSD",
        .side = fx::FxOrderSide::Buy,
        .type = fx::FxOrderType::Market,
        .qty = 1.0,
        .limit_price = std::nullopt,
        .created_at = bar.datetime,
        .client_id = "market-1",
    });
    out_orders.push_back(fx::FxOrder{
        .symbol = "EURUSD",
        .side = fx::FxOrderSide::Sell,
        .type = fx::FxOrderType::Limit,
        .qty = 2.0,
        .limit_price = 1.2345,
        .created_at = bar.datetime,
        .client_id = "limit-1",
    });
  }

  std::uint64_t calls = 0;
};

void test_strategy_receives_closed_bar_and_mutable_state() {
  CaptureStrategy strategy;
  fx::FxMarketState state;
  fx::FxBar bar{
      .datetime = 1000U,
      .open = 1.10,
      .high = 1.20,
      .low = 1.05,
      .close = 1.15,
      .volume = 1000.0,
  };
  std::vector<fx::FxOrder> out_orders;

  strategy.on_closed_bar(bar, state, out_orders);

  assert(strategy.calls == 1U);
  assert(std::abs(state.equity - 1.15) < 1e-9);
  assert(std::abs(state.position.quantity - 1.0) < 1e-9);
  assert(out_orders.size() == 2U);
  assert(out_orders[0].type == fx::FxOrderType::Market);
  assert(out_orders[1].type == fx::FxOrderType::Limit);
  assert(out_orders[1].limit_price.has_value());
  assert(std::abs(*out_orders[1].limit_price - 1.2345) < 1e-9);
}

void test_proving_strategy_emits_one_order_then_stops() {
  fx::SingleShotFxStrategy strategy{"EURUSD", 1.0};
  fx::FxMarketState state;
  fx::FxBar bar{
      .datetime = 1000U,
      .open = 1.10,
      .high = 1.20,
      .low = 1.05,
      .close = 1.15,
      .volume = 1000.0,
  };
  std::vector<fx::FxOrder> out_orders;

  strategy.on_closed_bar(bar, state, out_orders);
  assert(out_orders.size() == 1U);
  assert(out_orders[0].symbol == "EURUSD");
  assert(out_orders[0].side == fx::FxOrderSide::Buy);
  assert(out_orders[0].type == fx::FxOrderType::Market);
  assert(std::abs(out_orders[0].qty - 1.0) < 1e-9);

  out_orders.clear();
  strategy.on_closed_bar(bar, state, out_orders);
  assert(out_orders.empty());
}

} // namespace

int main() {
  test_strategy_receives_closed_bar_and_mutable_state();
  test_proving_strategy_emits_one_order_then_stops();
  return 0;
}
