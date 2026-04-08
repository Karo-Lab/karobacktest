#pragma once

#include "engines/fx/types/types.hpp"

#include <cstdint>
#include <string>

namespace fx {

class FxAccountant {
public:
  FxAccountant() = default;

  void reset(std::string symbol = {}, std::string timeframe = {},
             double initial_cash = 0.0);

  void record_fill(const FxFill &fill);
  void mark_to_market(const FxBar &bar);

  const FxMarketState &state() const;
  double cash() const;
  double equity() const;
  double realized_pnl() const;
  double unrealized_pnl() const;
  double total_fees() const;

  FxBacktestResult snapshot(std::uint64_t start_ts = 0U,
                            std::uint64_t end_ts = 0U) const;

private:
  void update_equity();
  void validate_fill(const FxFill &fill) const;
  double valuation_price() const;

  FxMarketState state_;
  double initial_cash_ = 0.0;
  double mark_price_ = 0.0;
  double total_fees_ = 0.0;
  std::uint64_t num_fills_ = 0U;
  bool has_mark_ = false;
};

} // namespace fx
