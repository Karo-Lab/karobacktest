#include "engines/fx/engine/simulator.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace fx {

namespace {

FxFill make_fill(const FxOrder &order, const FxBar &bar, double price) {
  return FxFill{
      .symbol = order.symbol,
      .client_id = order.client_id,
      .side = order.side,
      .price = price,
      .qty = order.qty,
      .fee = 0.0,
      .ts = bar.datetime,
  };
}

} // namespace

void FxSimulator::reset(std::string symbol, std::string timeframe,
                        double initial_cash) {
  symbol_ = std::move(symbol);
  timeframe_ = std::move(timeframe);
  pending_orders_.clear();
  accountant_.reset(symbol_, timeframe_, initial_cash);
}

const FxAccountant &FxSimulator::accountant() const { return accountant_; }

void FxSimulator::validate_order(const FxOrder &order) const {
  if (order.symbol.empty()) {
    throw std::runtime_error("FX order symbol must not be empty");
  }

  if (!symbol_.empty() && order.symbol != symbol_) {
    throw std::runtime_error("FX order symbol does not match simulator symbol");
  }

  if (order.qty <= 0.0) {
    throw std::runtime_error("FX order quantity must be positive");
  }

  if (order.type == FxOrderType::Limit && !order.limit_price.has_value()) {
    throw std::runtime_error("FX limit order must have a limit price");
  }
}

bool FxSimulator::should_fill_on_bar(const FxOrder &order, const FxBar &bar) {
  if (order.type == FxOrderType::Market) {
    return true;
  }

  const double limit = order.limit_price.value_or(0.0);
  if (order.side == FxOrderSide::Buy) {
    return bar.low <= limit;
  }

  return bar.high >= limit;
}

double FxSimulator::resolve_fill_price(const FxOrder &order, const FxBar &bar) {
  if (order.type == FxOrderType::Market) {
    return bar.open;
  }

  return order.limit_price.value_or(bar.open);
}

void FxSimulator::execute_order(const FxOrder &order, const FxBar &bar) {
  if (!should_fill_on_bar(order, bar)) {
    return;
  }

  const auto fill_price = resolve_fill_price(order, bar);
  accountant_.record_fill(make_fill(order, bar, fill_price));
}

void FxSimulator::process_pending_orders(const FxBar &bar) {
  for (const auto &pending : pending_orders_) {
    execute_order(pending.order, bar);
  }

  pending_orders_.clear();
}

void FxSimulator::queue_strategy_orders(std::vector<FxOrder> &orders) {
  std::vector<PendingOrder> next_pending_orders;
  next_pending_orders.reserve(orders.size());

  for (auto &order : orders) {
    validate_order(order);
    next_pending_orders.push_back(PendingOrder{.order = std::move(order)});
  }

  pending_orders_ = std::move(next_pending_orders);
}

FxBacktestResult FxSimulator::run(std::string symbol, std::string timeframe,
                                  std::span<const FxBar> bars,
                                  IFxStrategy &strategy,
                                  double initial_cash) {
  reset(std::move(symbol), std::move(timeframe), initial_cash);
  strategy.reset();

  if (bars.empty()) {
    return accountant_.snapshot();
  }

  std::vector<FxOrder> out_orders;
  out_orders.reserve(4U);

  for (std::size_t i = 0; i < bars.size(); ++i) {
    const auto &bar = bars[i];

    if (i > 0U) {
      process_pending_orders(bar);
    }

    accountant_.mark_to_market(bar);

    FxMarketState strategy_state = accountant_.state();
    out_orders.clear();
    strategy.on_closed_bar(bar, strategy_state, out_orders);
    queue_strategy_orders(out_orders);
  }

  return accountant_.snapshot(bars.front().datetime, bars.back().datetime);
}

} // namespace fx
