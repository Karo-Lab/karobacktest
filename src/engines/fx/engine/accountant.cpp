#include "engines/fx/engine/accountant.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace fx {
namespace {

double weighted_average(double current_qty, double current_avg, double fill_qty,
                        double fill_price) {
  const double total_qty = current_qty + fill_qty;
  if (total_qty <= 0.0) {
    return 0.0;
  }

  return ((current_qty * current_avg) + (fill_qty * fill_price)) / total_qty;
}

} // namespace

void FxAccountant::reset(std::string symbol, std::string timeframe,
                         double initial_cash) {
  state_ = FxMarketState{};
  state_.symbol = std::move(symbol);
  state_.timeframe = std::move(timeframe);
  state_.cash = initial_cash;
  state_.equity = initial_cash;
  initial_cash_ = initial_cash;
  mark_price_ = 0.0;
  total_fees_ = 0.0;
  num_fills_ = 0U;
  has_mark_ = false;
}

void FxAccountant::validate_fill(const FxFill &fill) const {
  if (fill.qty <= 0.0) {
    throw std::runtime_error("FX fill quantity must be positive");
  }

  if (fill.symbol.empty()) {
    throw std::runtime_error("FX fill symbol must not be empty");
  }

  if (!state_.symbol.empty() && fill.symbol != state_.symbol) {
    throw std::runtime_error("FX fill symbol does not match accountant symbol");
  }
}

double FxAccountant::valuation_price() const {
  return has_mark_ ? mark_price_ : state_.position.avg_price;
}

void FxAccountant::record_fill(const FxFill &fill) {
  validate_fill(fill);

  auto &position = state_.position;
  state_.cash -= fill.fee;
  total_fees_ += fill.fee;
  num_fills_ += 1U;

  if (fill.side == FxOrderSide::Buy) {
    state_.cash -= fill.price * fill.qty;

    if (position.quantity >= 0.0) {
      position.avg_price =
          position.quantity <= 0.0
              ? fill.price
              : weighted_average(position.quantity, position.avg_price,
                                 fill.qty, fill.price);
      position.quantity += fill.qty;
    } else {
      const double short_qty = -position.quantity;
      const double close_qty = std::min(fill.qty, short_qty);
      position.realized_pnl += (position.avg_price - fill.price) * close_qty;

      const double remaining = fill.qty - close_qty;
      if (remaining > 0.0) {
        position.quantity = remaining;
        position.avg_price = fill.price;
      } else {
        position.quantity = -(short_qty - close_qty);
        if (position.quantity == 0.0) {
          position.avg_price = 0.0;
        }
      }
    }
  } else {
    state_.cash += fill.price * fill.qty;

    if (position.quantity <= 0.0) {
      const double short_qty = -position.quantity;
      position.avg_price =
          position.quantity >= 0.0
              ? fill.price
              : weighted_average(short_qty, position.avg_price, fill.qty,
                                 fill.price);
      position.quantity -= fill.qty;
    } else {
      const double long_qty = position.quantity;
      const double close_qty = std::min(fill.qty, long_qty);
      position.realized_pnl += (fill.price - position.avg_price) * close_qty;

      const double remaining = fill.qty - close_qty;
      if (remaining > 0.0) {
        position.quantity = -remaining;
        position.avg_price = fill.price;
      } else {
        position.quantity = long_qty - close_qty;
        if (position.quantity == 0.0) {
          position.avg_price = 0.0;
        }
      }
    }
  }

  update_equity();
}

void FxAccountant::mark_to_market(const FxBar &bar) {
  if (has_mark_) {
    state_.previous_bar = state_.current_bar;
  }

  state_.current_bar = bar;
  mark_price_ = bar.close;
  has_mark_ = true;
  update_equity();
}

void FxAccountant::update_equity() {
  state_.equity = state_.cash + (state_.position.quantity * valuation_price());
}

const FxMarketState &FxAccountant::state() const { return state_; }

double FxAccountant::cash() const { return state_.cash; }

double FxAccountant::equity() const { return state_.equity; }

double FxAccountant::realized_pnl() const { return state_.position.realized_pnl; }

double FxAccountant::unrealized_pnl() const {
  if (state_.position.quantity == 0.0) {
    return 0.0;
  }

  return (valuation_price() - state_.position.avg_price) *
         state_.position.quantity;
}

double FxAccountant::total_fees() const { return total_fees_; }

FxBacktestResult FxAccountant::snapshot(std::uint64_t start_ts,
                                        std::uint64_t end_ts) const {
  return FxBacktestResult{
      .symbol = state_.symbol,
      .timeframe = state_.timeframe,
      .total_pnl = equity() - initial_cash_,
      .realized_pnl = realized_pnl(),
      .unrealized_pnl = unrealized_pnl(),
      .total_fees = total_fees_,
      .num_fills = num_fills_,
      .start_ts = start_ts,
      .end_ts = end_ts,
  };
}

} // namespace fx
