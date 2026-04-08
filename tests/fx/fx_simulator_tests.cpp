#include "engines/fx/engine/simulator.hpp"
#include "engines/fx/data/loader.hpp"
#include "strategies/fx/strategy.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct EmitOnceStrategy final : fx::IFxStrategy {
  explicit EmitOnceStrategy(fx::FxOrder order) : order_(std::move(order)) {}

  void reset() override {
    submitted_ = false;
    calls_ = 0U;
  }

  void on_closed_bar(const fx::FxBar &bar, fx::FxMarketState &state,
                     std::vector<fx::FxOrder> &out_orders) override {
    ++calls_;
    observed_bars_.push_back(bar.datetime);
    observed_equity_.push_back(state.equity);

    if (submitted_) {
      return;
    }

    out_orders.push_back(order_);
    submitted_ = true;
  }

  fx::FxOrder order_;
  bool submitted_ = false;
  std::uint64_t calls_ = 0U;
  std::vector<std::uint64_t> observed_bars_;
  std::vector<double> observed_equity_;
};

fx::FxBar make_bar(std::uint64_t ts, double open, double high, double low,
                   double close) {
  return fx::FxBar{
      .datetime = ts,
      .open = open,
      .high = high,
      .low = low,
      .close = close,
      .volume = 1000.0,
  };
}

fx::FxOrder make_order(std::string_view symbol, fx::FxOrderSide side,
                       fx::FxOrderType type, double qty, double limit_price,
                       std::uint64_t created_at, std::string_view client_id) {
  return fx::FxOrder{
      .symbol = std::string(symbol),
      .side = side,
      .type = type,
      .qty = qty,
      .limit_price = limit_price,
      .created_at = created_at,
      .client_id = std::string(client_id),
  };
}

void test_market_order_fills_on_next_bar_open_and_marks_last_close() {
  const std::vector<fx::FxBar> bars{
      make_bar(1000U, 10.0, 11.0, 9.0, 10.0),
      make_bar(2000U, 20.0, 25.0, 18.0, 22.0),
  };
  EmitOnceStrategy strategy(make_order("EURUSD", fx::FxOrderSide::Buy,
                                        fx::FxOrderType::Market, 1.0, 0.0,
                                        1000U, "market-1"));
  fx::FxSimulator simulator;

  const auto result =
      simulator.run("EURUSD", "M1", std::span<const fx::FxBar>(bars),
                    strategy, 0.0);

  assert(strategy.calls_ == 2U);
  assert(result.symbol == "EURUSD");
  assert(result.timeframe == "M1");
  assert(result.num_fills == 1U);
  assert(std::abs(result.realized_pnl) < 1e-9);
  assert(std::abs(result.unrealized_pnl - 2.0) < 1e-9);
  assert(std::abs(result.total_pnl - 2.0) < 1e-9);
  assert(result.start_ts == 1000U);
  assert(result.end_ts == 2000U);
}

void test_limit_buy_fills_on_next_bar_low_at_limit() {
  const std::vector<fx::FxBar> bars{
      make_bar(1000U, 10.0, 11.0, 9.8, 10.0),
      make_bar(2000U, 9.0, 9.2, 8.5, 9.8),
  };
  EmitOnceStrategy strategy(make_order("EURUSD", fx::FxOrderSide::Buy,
                                        fx::FxOrderType::Limit, 1.0, 9.5,
                                        1000U, "limit-buy-1"));
  fx::FxSimulator simulator;

  const auto result =
      simulator.run("EURUSD", "M1", std::span<const fx::FxBar>(bars),
                    strategy, 0.0);

  assert(result.num_fills == 1U);
  assert(std::abs(result.realized_pnl) < 1e-9);
  assert(std::abs(result.unrealized_pnl - 0.3) < 1e-9);
  assert(std::abs(result.total_pnl - 0.3) < 1e-9);
}

void test_limit_buy_does_not_fill_on_same_bar() {
  const std::vector<fx::FxBar> bars{
      make_bar(1000U, 10.0, 11.0, 9.0, 10.0),
      make_bar(2000U, 10.0, 10.2, 9.8, 10.0),
  };
  EmitOnceStrategy strategy(make_order("EURUSD", fx::FxOrderSide::Buy,
                                        fx::FxOrderType::Limit, 1.0, 9.5,
                                        1000U, "limit-buy-2"));
  fx::FxSimulator simulator;

  const auto result =
      simulator.run("EURUSD", "M1", std::span<const fx::FxBar>(bars),
                    strategy, 0.0);

  assert(result.num_fills == 0U);
  assert(std::abs(result.total_pnl) < 1e-9);
}

void test_limit_sell_fills_on_next_bar_high_at_limit() {
  const std::vector<fx::FxBar> bars{
      make_bar(1000U, 10.0, 10.2, 9.8, 10.0),
      make_bar(2000U, 9.5, 10.5, 9.4, 9.8),
  };
  EmitOnceStrategy strategy(make_order("EURUSD", fx::FxOrderSide::Sell,
                                        fx::FxOrderType::Limit, 1.0, 10.0,
                                        1000U, "limit-sell-1"));
  fx::FxSimulator simulator;

  const auto result =
      simulator.run("EURUSD", "M1", std::span<const fx::FxBar>(bars),
                    strategy, 0.0);

  assert(result.num_fills == 1U);
  assert(std::abs(result.realized_pnl) < 1e-9);
  assert(std::abs(result.unrealized_pnl - 0.2) < 1e-9);
  assert(std::abs(result.total_pnl - 0.2) < 1e-9);
}

void test_fixture_round_trip_through_simulator() {
  const auto fixture = std::filesystem::path(__FILE__).parent_path() /
                       "fixtures" / "EURUSD_M1.csv";
  const auto bars = fx::load_fx_bars(fixture);

  fx::SingleShotFxStrategy strategy{"EURUSD", 1.0};
  fx::FxSimulator simulator;
  const auto result = simulator.run("EURUSD", "M1",
                                    std::span<const fx::FxBar>(bars),
                                    strategy, 1000.0);

  const auto &state = simulator.accountant().state();
  assert(result.num_fills == 1U);
  assert(std::abs(state.position.quantity - 1.0) < 1e-9);
  assert(std::abs(state.position.avg_price - 1.20) < 1e-9);
  assert(std::abs(result.total_pnl - 0.04) < 1e-9);
  assert(std::abs(state.equity - 1000.04) < 1e-9);
}

} // namespace

int main() {
  test_market_order_fills_on_next_bar_open_and_marks_last_close();
  test_limit_buy_fills_on_next_bar_low_at_limit();
  test_limit_buy_does_not_fill_on_same_bar();
  test_limit_sell_fills_on_next_bar_high_at_limit();
  test_fixture_round_trip_through_simulator();
  return 0;
}
