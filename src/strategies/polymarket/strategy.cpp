#include "strategy.hpp"

#include <string>

SingleShotStrategy::SingleShotStrategy(std::int8_t token_id, float quantity)
    : token_id_(token_id), quantity_(quantity) {}

void SingleShotStrategy::reset() {
  submitted_ = false;
  next_order_id_ = 0U;
}

void SingleShotStrategy::on_event(const std::vector<MarketEvent> &events,
                                  EngineTypes::MarketState &market_state,
                                  std::vector<Order> &out_orders) {
  (void)market_state;
  if (submitted_) {
    return;
  }

  for (const auto &event : events) {
    if (!(event.ev & DEPTH_SNAPSHOT) || event.token_id != token_id_ ||
        event.side != ASK) {
      continue;
    }

    const auto &book =
        token_id_ == UP_TOKEN ? market_state.up_book : market_state.down_book;
    const float price =
        book.best_ask > 0.0F ? book.best_ask : static_cast<float>(event.px);

    out_orders.push_back(Order{
        .price = price,
        .qty_orig = quantity_,
        .qty_leaves = quantity_,
        .client_id = next_client_id(),
        .token_id = token_id_,
        .side = BID,
    });
    submitted_ = true;
    return;
  }
}

void SingleShotStrategy::on_fill(const EngineTypes::Fill &fill) {
  (void)fill;
}

void SingleShotStrategy::on_order_update(const Order &order) {
  (void)order;
}

std::string SingleShotStrategy::next_client_id() {
  return "single-shot-" + std::to_string(next_order_id_++);
}
