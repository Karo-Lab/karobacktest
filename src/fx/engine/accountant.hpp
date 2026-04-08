#pragma once

#include "fx/types/types.hpp"

#include <optional>

namespace fx {

class FxAccountant {
public:
  explicit FxAccountant(double initial_cash = 0.0);

  void reset(double initial_cash);
  void record_fill(const FxFill &fill);
  void mark_to_market(double price);

  const FxPosition &position() const;
  double cash() const;
  double realized_pnl() const;
  double unrealized_pnl() const;
  double total_fees() const;
  double equity() const;

private:
  void apply_buy(double price, double quantity);
  void apply_sell(double price, double quantity);

  FxPosition position_{};
  double cash_ = 0.0;
  double realized_pnl_ = 0.0;
  double total_fees_ = 0.0;
  std::optional<double> mark_price_ = std::nullopt;
};

} // namespace fx
