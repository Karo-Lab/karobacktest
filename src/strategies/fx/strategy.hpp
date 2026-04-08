#pragma once

#include "engines/fx/types/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fx {

struct IFxStrategy {
  virtual ~IFxStrategy() = default;

  virtual void reset() {}
  virtual void on_closed_bar(const FxBar &bar, FxMarketState &state,
                             std::vector<FxOrder> &out_orders) = 0;
};

class SingleShotFxStrategy final : public IFxStrategy {
public:
  explicit SingleShotFxStrategy(std::string symbol = {},
                                double quantity = 1.0);

  void reset() override;
  void on_closed_bar(const FxBar &bar, FxMarketState &state,
                     std::vector<FxOrder> &out_orders) override;

private:
  std::string next_client_id();

  std::string symbol_;
  double quantity_ = 1.0;
  bool submitted_ = false;
  std::uint64_t next_order_id_ = 0U;
};

} // namespace fx
