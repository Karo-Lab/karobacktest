#pragma once

#include "engines/fx/engine/accountant.hpp"
#include "strategies/fx/strategy.hpp"
#include "engines/fx/types/types.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fx {

class FxSimulator {
public:
  FxSimulator() = default;

  void reset(std::string symbol = {}, std::string timeframe = {},
             double initial_cash = 0.0);

  FxBacktestResult run(std::string symbol, std::string timeframe,
                       std::span<const FxBar> bars, IFxStrategy &strategy,
                       double initial_cash = 0.0);

  const FxAccountant &accountant() const;

private:
  struct PendingOrder {
    FxOrder order;
  };

  void process_pending_orders(const FxBar &bar);
  void queue_strategy_orders(std::vector<FxOrder> &orders);
  void execute_order(const FxOrder &order, const FxBar &bar);
  static double resolve_fill_price(const FxOrder &order, const FxBar &bar);
  static bool should_fill_on_bar(const FxOrder &order, const FxBar &bar);
  void validate_order(const FxOrder &order) const;

  FxAccountant accountant_;
  std::string symbol_;
  std::string timeframe_;
  std::vector<PendingOrder> pending_orders_;
};

} // namespace fx
