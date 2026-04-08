#pragma once

#include "engines/polymarket/engine/accountant.hpp"
#include "engines/polymarket/engine/queue.hpp"
#include "types/types.hpp"
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

using Order = EngineTypes::Order;
using MatchResult = EngineTypes::MatchResult;
using OrderBook = EngineTypes::OrderBook;
using MarketEvent = KaroBTCoreData::MarketEvent;

class MatchingEngine {
private:
  std::optional<std::unique_ptr<IQueueModel>> queue_model_;
  std::optional<std::unique_ptr<IFeeModel>> fee_model;
  std::optional<float> max_position;
  float taker_fee = 0.0;
  float maker_fee = 0.0;
  float maker_rebate = 0.0;
  bool allow_partial = true;

public:
  float calculate_taker_fee(float price, float qty) const;
  float calculate_maker_fee(float price, float qty) const;
  bool is_order_valid(const Order &order, float current_position = 0.0) const;
  MatchResult try_taker_fill(Order &order, const OrderBook &order_book,
                             std::uint64_t ts) const;
  void try_taker_fill_with_depth(Order &order,
                                        const OrderBook &order_book,
                                        std::uint64_t ts, std::vector<EngineTypes::Fill>& out_fills) const;
  MatchResult
  try_maker_fill(Order &order, const MarketEvent &event,
                 float total_qty_at_price, std::uint64_t ts,
                 std::optional<float> trade_qty = std::nullopt) const;
  void update_queue_from_depth(Order &order, float old_qty,
                               float new_qty) const;
  bool check_order_cross_spread(const Order &order,
                                const OrderBook &orderbook) const;
  float get_initial_queue_position(const Order &order,
                                   const OrderBook &order_book) const;
  bool has_queue_model();
  IQueueModel* queue_model();
};
