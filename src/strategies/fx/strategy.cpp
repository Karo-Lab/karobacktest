#include "strategies/fx/strategy.hpp"

#include <string>
#include <utility>

namespace fx {

SingleShotFxStrategy::SingleShotFxStrategy(std::string symbol,
                                           double quantity)
    : symbol_(std::move(symbol)), quantity_(quantity) {}

void SingleShotFxStrategy::reset() {
  submitted_ = false;
  next_order_id_ = 0U;
}

void SingleShotFxStrategy::on_closed_bar(const FxBar &bar, FxMarketState &state,
                                         std::vector<FxOrder> &out_orders) {
  (void)state;
  if (submitted_) {
    return;
  }

  out_orders.push_back(FxOrder{
      .symbol = symbol_,
      .side = FxOrderSide::Buy,
      .type = FxOrderType::Market,
      .qty = quantity_,
      .limit_price = std::nullopt,
      .created_at = bar.datetime,
      .client_id = next_client_id(),
  });
  submitted_ = true;
}

std::string SingleShotFxStrategy::next_client_id() {
  return "fx-single-shot-" + std::to_string(next_order_id_++);
}

} // namespace fx
