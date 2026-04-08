#pragma once

#include "engines/polymarket/engine/matching.hpp"
#include "types/types.hpp"
#include <cstdint>
#include <string>
#include <vector>

struct IStrategy {
  virtual ~IStrategy() = default;
  virtual void reset() {}
  virtual void on_event(const std::vector<MarketEvent> &events,
                        EngineTypes::MarketState &market_state,
                        std::vector<Order> &out_orders) = 0;
  virtual void on_fill(const EngineTypes::Fill& fill) = 0;
  virtual void on_order_update(const Order& order) = 0;
};

class SingleShotStrategy final : public IStrategy {
public:
  explicit SingleShotStrategy(std::int8_t token_id = UP_TOKEN,
                              float quantity = 1.0F);

  void reset() override;
  void on_event(const std::vector<MarketEvent> &events,
                EngineTypes::MarketState &market_state,
                std::vector<Order> &out_orders) override;
  void on_fill(const EngineTypes::Fill& fill) override;
  void on_order_update(const Order& order) override;

private:
  std::string next_client_id();

  std::int8_t token_id_;
  float quantity_;
  bool submitted_ = false;
  std::uint64_t next_order_id_ = 0U;
};
