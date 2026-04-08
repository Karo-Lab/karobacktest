#include "matching.hpp"
#include "engines/polymarket/engine/accountant.hpp"
#include "types/types.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <vector>

float MatchingEngine::calculate_taker_fee(float price, float qty) const {
  if (fee_model) {
    return fee_model->get()->taker_fee(price, qty);
  }

  return price * qty * taker_fee;
}

float MatchingEngine::calculate_maker_fee(float price, float qty) const {
  if (fee_model) {
    return fee_model->get()->maker_fee(price, qty);
  }

  return price * qty * (maker_fee - maker_rebate);
}

/// Validate order against risk controls
///
/// Args:
///     - order: Order to validate
///     - current_position: current position size for this token
///
bool MatchingEngine::is_order_valid(const Order &order,
                                    float current_position) const {
  if (order.price > PolymarketConfig::PRICE_MAX ||
      order.price < PolymarketConfig::PRICE_MIN) {
    return false;
  }
  if (max_position) {
    auto new_position = 0.0F;
    if (order.side == BID) {
      new_position = current_position + order.qty_orig;
    } else {
      new_position = current_position - order.qty_orig;
    }

    if (std::abs(new_position) > max_position) {
      return false;
    }
  }

  return true;
}

/// Attempt to aggressively fill a taker order (fill all at top level)
///
/// A taker order crosses the spread:
///     - BUY order fills at best_ask
///     - SELL order fills at best_bid
///
/// Args:
///     - order: Order to fill
///     - book: current order book
///     - ts: current timestamp (nanoseconds)
///
/// Returns:
///     - MatchResult with fill details if successfull
MatchResult MatchingEngine::try_taker_fill(Order &order,
                                           const OrderBook &order_book,
                                           std::uint64_t ts) const {
  if (!order.is_active()) {
    return MatchResult(false);
  }

  auto fill_price = 0.0F;
  auto available_qty = 0.0F;

  if (order.is_buy()) {
    // Buying order - check if order price cross the ask
    if (order.price < order_book.best_ask) {
      return MatchResult(false);
    }

    // taker buy fill at best ask
    fill_price = order_book.best_ask;
    available_qty = order_book.best_ask_qty;
  }

  if (order.is_sell()) {
    // Selling order - check if order price cross the bid
    if (order.price > order_book.best_bid) {
      return MatchResult(false);
    }

    // taker sell fill at best bid
    fill_price = order_book.best_bid;
    available_qty = order_book.best_bid_qty;
  }

  // Calculate fill quantity
  auto fill_qty = std::min(order.qty_leaves, available_qty);

  if (fill_qty <= 0) {
    return MatchResult(false);
  }

  // handle partial fill
  if (!allow_partial && fill_qty < order.qty_leaves) {
    return MatchResult(false);
  }

  // calculate taker fee
  auto fee = calculate_taker_fee(fill_price, fill_qty);

  // calculate slippage
  auto slippage =
      order.is_buy() ? fill_price - order.price : order.price - fill_price;

  EngineTypes::Fill fill = EngineTypes::Fill{.order_id = order.client_id,
                                             .token_id = order.token_id,
                                             .side = order.side,
                                             .price = fill_price,
                                             .qty = fill_qty,
                                             .fee = fee,
                                             .fill_type = FILL_TAKER,
                                             .ts = ts};

  // Update order state after taker fill
  order.qty_leaves -= fill_qty;
  order.filled_qty += fill_qty;

  auto total_value =
      order.avg_fill_px * (order.filled_qty - fill_qty) + fill_price * fill_qty;

  order.avg_fill_px = total_value / order.filled_qty;

  // Update order status
  if (order.qty_leaves <= 0) {
    order.status = STATUS_FILLED;
  } else {
    order.status = STATUS_PARTIAL;
  }

  order.last_update_ts = ts;

  return MatchResult(true, fill, order.qty_leaves, slippage);
}

/// Attempt to fill taker order walk through the orderbook depth
///
/// This handles slippage when order size exceeds best level
///
/// Args:
///     - order: Order to fill
///     - order_nook: OrderBook with depth arrays
///     - ts: Current timestamp
void MatchingEngine::try_taker_fill_with_depth(
    Order &order, const OrderBook &order_book, std::uint64_t ts,
    std::vector<EngineTypes::Fill> &out_fills) const {
  if (!order.is_active())
    return;

  // get depth array of opposite side of the order side
  auto depth = order.is_buy() ? order_book.ask_depth : order_book.bid_depth;

  if (!depth || (*depth).empty()) {
    // Fall back to aggressive taker fill if book is empty
    auto result = try_taker_fill(order, order_book, ts);

    if (result.filled) {
      out_fills.push_back(std::move(*result.fill));
    }

    return;
  }

  // Handle no partial filled
  if (!allow_partial) {
    auto total_available = 0.0F;
    for (const auto &lvl : *depth) {
      if (order.is_buy() && lvl.price > order.price) {
        break;
      }
      if (order.is_sell() && lvl.price < order.price) {
        break;
      }

      total_available += lvl.qty;

      if (total_available < order.qty_leaves) {
        return;
      }
    }
  }

  // Walk through the depth
  auto remaining = order.qty_leaves;

  auto total_fill_value = order.filled_qty * order.avg_fill_px;

  for (const auto &lvl : *depth) {
    if (remaining <= 0) {
      break;
    }

    if (order.is_buy() && lvl.price > order.price) {
      break;
    }
    if (order.is_sell() && lvl.price < order.price) {
      break;
    }

    auto fill_qty = std::min(remaining, lvl.qty);
    auto fee = calculate_taker_fee(lvl.price, fill_qty);

    EngineTypes::Fill fill = EngineTypes::Fill{.fill_type = FILL_TAKER,
                                               .fee = fee,
                                               .order_id = order.client_id,
                                               .side = order.side,
                                               .price = lvl.price,
                                               .qty = fill_qty,
                                               .ts = ts,
                                               .token_id = order.token_id};

    out_fills.push_back(std::move(fill));

    remaining -= fill_qty;

    // Update order
    order.qty_leaves -= fill_qty;
    order.filled_qty += fill_qty;

    total_fill_value += lvl.price * fill_qty;
    order.avg_fill_px =
        order.filled_qty > 0 ? total_fill_value / order.filled_qty : 0.0F;
  }

  order.status = order.qty_leaves <= 0 ? STATUS_FILLED : STATUS_PARTIAL;

  order.last_update_ts = ts;
}

/// Attempt to fill maker order baes on queue positions
///
/// Args:
///     - order: Resting order in the book
///     - event: MarketEvent
///     - total_qty_at_price: Total quantity at order's price level
///     - ts: Current timestamp
///
MatchResult
MatchingEngine::try_maker_fill(Order &order, const MarketEvent &event,
                               float total_qty_at_price, std::uint64_t ts,
                               std::optional<float> trade_qty) const {
  if (!order.is_active() || order.status != STATUS_OPEN)
    return MatchResult(false);

  // Only process trade event
  if (!(event.ev & TRADE_INFERRED))
    return MatchResult(false);

  // Trade must be on opposite side
  if (event.side == order.side)
    return MatchResult(false);

  // Trade must be at out price level (or better)
  if (order.is_buy() && event.px > order.price)
    return MatchResult(false);
  if (order.is_sell() && event.px < order.price)
    return MatchResult(false);

  trade_qty = trade_qty.value_or(event.qty);

  if (trade_qty <= 0)
    return MatchResult(false);

  auto fill_qty = 0.0F;
  if (!queue_model_) {
    fill_qty = std::min(order.qty_leaves, *trade_qty);
  } else {
    if (*queue_model_) {
      order.queue_state = order.queue_state.value_or(
          (*queue_model_)->new_order(total_qty_at_price));
    }

    (*queue_model_)->on_trade(*order.queue_state, *trade_qty);
    fill_qty = (*queue_model_)->get_fill_qty(*order.queue_state);

    if (fill_qty <= 0) {
      return MatchResult{.filled = false, .remaining_qty = fill_qty};
    }

    fill_qty = std::min(fill_qty, order.qty_leaves);
  }

  if (fill_qty <= 0)
    return MatchResult(false);

  if (!allow_partial && fill_qty < order.qty_leaves)
    return MatchResult(false);

  auto fee = calculate_maker_fee(order.price, fill_qty);

  EngineTypes::Fill fill = EngineTypes::Fill{.fill_type = FILL_MAKER,
                                             .fee = fee,
                                             .order_id = order.client_id,
                                             .qty = fill_qty,
                                             .side = order.side,
                                             .token_id = order.token_id,
                                             .ts = ts};

  order.qty_leaves -= fill_qty;
  order.filled_qty += fill_qty;

  if (order.filled_qty > 0) {
    auto total_value = order.avg_fill_px * (order.filled_qty - fill_qty) +
                       order.price * fill_qty;
    order.avg_fill_px = total_value / order.filled_qty;
  }

  if (order.qty_leaves <= 0) {
    order.status = STATUS_FILLED;
  } else {
    order.status = STATUS_PARTIAL;
    if (order.queue_state) {
      (*order.queue_state).front_q_qty = 0.0;
    }
  }

  order.last_update_ts = ts;

  return MatchResult{
      .filled = true,
      .fill = fill,
      .remaining_qty = order.qty_leaves,
      .slippage = 0.0 // Maker fills at limit price.
  };
}

/// Update order queue position from order book depth change
void MatchingEngine::update_queue_from_depth(Order &order, float old_qty,
                                             float new_qty) const {
  if (order.status != STATUS_OPEN || !queue_model_ || !order.queue_state)
    return;

  (*queue_model_).get()->on_depth_change(*order.queue_state, old_qty, new_qty);
}

bool MatchingEngine::check_order_cross_spread(const Order& order, const OrderBook& order_book) const {
    return order.is_buy() ? order.price >= order_book.best_ask : order.price <= order_book.best_bid;
}

/// Calculate initial queue position for a new maker order
/// 
/// Args:
///     - order: new order to place
///     - order_book: Current orderbook
float MatchingEngine::get_initial_queue_position(const Order& order, const OrderBook& order_book) const {
    auto total_qty = 0.0F;
    
    auto depth = order.is_buy() ? order_book.bid_depth : order_book.ask_depth;
    
    if (order.is_buy()) {
        if (depth) {
            for (const auto& lvl : *depth) {
                
            }
        }
    }
}

bool MatchingEngine::has_queue_model() {
    return queue_model_.has_value() && queue_model_->get() != nullptr;
}

IQueueModel* MatchingEngine::queue_model() {
    if (!has_queue_model()) {
        return nullptr;
    }

    return queue_model_->get();
}
