#include "simulator.hpp"
#include "engines/polymarket/engine/accountant.hpp"
#include "engines/polymarket/feed/feed.hpp"
#include "engines/polymarket/engine/matching.hpp"
#include "types/types.hpp"
#include "util/util.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

constexpr std::int64_t PRICE_KEY_SCALE = 10'000;

std::int64_t rounded_price_key(float price) {
  return static_cast<std::int64_t>(std::llround(price * PRICE_KEY_SCALE));
}

std::uint64_t response_latency(
    const std::optional<std::unique_ptr<ILatencyModel>> &latency_model,
    std::uint64_t exch_ts) {
  if (!latency_model || !*latency_model) {
    return 0U;
  }
  return (*latency_model)->response(exch_ts, std::nullopt);
}

BacktestResult build_result(const SimulatorState &state,
                            Accountant &accountant, bool up_wins,
                            float final_inventory_cost,
                            std::uint64_t start_ts, std::uint64_t end_ts) {
  BacktestResult result{};
  result.slug = state.market_state.slug;
  result.outcome = up_wins ? "UP" : "DOWN";
  result.start_ts = start_ts;
  result.end_ts = end_ts;
  result.duration_ts = end_ts >= start_ts ? end_ts - start_ts : 0U;

  for (const auto &fill : state.fills) {
    result.num_trades += 1U;
    result.total_volumes += fill.price * fill.qty;
    result.filled_volumes += fill.qty;
    result.total_fees += fill.fee;

    if (fill.fill_type == FILL_MAKER) {
      result.num_maker_fills += 1U;
      result.maker_fees += fill.fee;
    } else {
      result.num_taker_fills += 1U;
      result.taker_fees += fill.fee;
    }

    if (fill.side == BID) {
      result.num_buys += 1U;
    } else {
      result.num_sells += 1U;
    }
  }

  result.trading_pnl = accountant.trading_pnl_value();
  result.settlement_pnl = accountant.settlement_pnl_value();
  result.maker_fees = accountant.maker_fees_total();
  result.taker_fees = accountant.taker_fees_total();
  result.total_fees = accountant.total_fees();
  result.num_buys = accountant.num_buys_count();
  result.num_sells = accountant.num_sells_count();
  result.final_inventory_cost = final_inventory_cost;
  result.max_up_positions = accountant.max_up_position_value();
  result.max_down_positions = accountant.max_down_position_value();
  result.max_capital_deployed = accountant.max_capital_deployed_value();
  result.exposure_ratio = accountant.exposure_ratio(result.duration_ts);
  result.orders_filled = static_cast<std::uint32_t>(state.filled_orders.size());
  result.orders_submitted = state.order_count;
  result.orders_cancelled =
      static_cast<std::uint32_t>(state.cancelled_orders.size());
  result.realized_pnl = accountant.realized_pnl();
  result.unrealized_pnl = accountant.unrealized_pnl();
  result.total_pnl = accountant.total_pnl();
  result._net_pnl = accountant.net_pnl();
  return result;
}

void submit_strategy_orders(Simulator &simulator, IStrategy &strategy,
                            std::uint64_t local_ts,
                            std::vector<Order> &out_orders) {
  (void)strategy;
  for (auto &order : out_orders) {
    simulator.submit_order(std::move(order), local_ts);
  }
}

} // namespace

const SimulatorState &Simulator::state() const { return simulator_state; }

void Simulator::add_open_order(core::gen_handle<Order> handle) {
  Order *order = simulator_state.orders_storage.get(handle);
  if (order == nullptr) {
    return;
  }

  simulator_state.open_order_by_client_id[order->client_id] = handle;

  auto &token_orders = simulator_state.open_orders_by_token[order->token_id];
  if (std::find(token_orders.begin(), token_orders.end(), handle) ==
      token_orders.end()) {
    token_orders.push_back(handle);
  }

  auto &side_orders =
      simulator_state.open_orders_by_token_price[order->token_id][order->side];
  auto &price_orders = side_orders[rounded_price_key(order->price)];
  if (std::find(price_orders.begin(), price_orders.end(), handle) ==
      price_orders.end()) {
    price_orders.push_back(handle);
  }
}

std::optional<Order> Simulator::remove_open_order(const std::string &client_id) {
  auto it = simulator_state.open_order_by_client_id.find(client_id);

  if (it == simulator_state.open_order_by_client_id.end()) {
    return std::nullopt;
  }

  auto handle = it->second;
  Order *order = simulator_state.orders_storage.get(handle);
  if (order == nullptr) {
    simulator_state.open_order_by_client_id.erase(it);
    return std::nullopt;
  }

  std::optional<Order> removed_order = *order;
  auto token_id = order->token_id;
  auto side = order->side;
  auto price = order->price;

  simulator_state.open_order_by_client_id.erase(it);

  {
    auto token_it = simulator_state.open_orders_by_token.find(token_id);
    if (token_it != simulator_state.open_orders_by_token.end()) {
      auto &orders = token_it->second;
      orders.erase(std::remove(orders.begin(), orders.end(), handle),
                   orders.end());
      if (orders.empty()) {
        simulator_state.open_orders_by_token.erase(token_it);
      }
    }
  }

  {
    auto token_it = simulator_state.open_orders_by_token_price.find(token_id);
    if (token_it != simulator_state.open_orders_by_token_price.end()) {
      auto side_it = token_it->second.find(side);
      if (side_it != token_it->second.end()) {
        auto price_it = side_it->second.find(rounded_price_key(price));
        if (price_it != side_it->second.end()) {
          auto &orders = price_it->second;
          orders.erase(std::remove(orders.begin(), orders.end(), handle),
                       orders.end());
          if (orders.empty()) {
            side_it->second.erase(price_it);
          }
        }

        if (side_it->second.empty()) {
          token_it->second.erase(side_it);
        }
      }

      if (token_it->second.empty()) {
        simulator_state.open_orders_by_token_price.erase(token_it);
      }
    }
  }

  return removed_order;
}

std::optional<std::string> Simulator::submit_order(Order order,
                                                   std::uint64_t submit_ts) {
  auto current_position = order.token_id == UP_TOKEN
                              ? accountant.up_quantity()
                              : accountant.down_quantity();

  if (!matching_engine.is_order_valid(order, current_position)) {
    return std::nullopt;
  }

  // Calculate latency
  order.submit_ts = submit_ts;

  std::uint64_t latency = 0U;
  if (latency_model && *latency_model) {
    latency = (*latency_model)->entry(submit_ts, &order);
  }

  order.entry_ts = submit_ts + latency;

  auto handle = simulator_state.orders_storage.insert(std::move(order));
  Order *stored_order = simulator_state.orders_storage.get(handle);
  if (stored_order == nullptr) {
    return std::nullopt;
  }

  // Submitted orders are pending until they arrive at the exchange.
  simulator_state.pending_order_by_client_id[stored_order->client_id] = handle;

  // Queue as pending
  simulator_state.pending_orders.push_back(InflightSubmitOrder{
      .order_handle = handle, .arrival_ts = stored_order->entry_ts});

  simulator_state.order_count += 1;
  simulator_state.submitted_volume += stored_order->qty_orig;

  return stored_order->client_id;
}

void Simulator::process_pending_orders(std::uint64_t exch_ts,
                                       std::optional<IStrategy *> strategy) {
  (void)strategy;
  auto &pen_orders = simulator_state.pending_orders;
  auto record_fill = [&](const Fill &fill, Order *order) {
    accountant.record_fill(fill);
    simulator_state.fills.push_back(fill);
    queue_fill_notification(fill, *order, exch_ts);
  };
  while (!pen_orders.empty()) {
    auto pending = pen_orders.front();
    if (pending.arrival_ts > exch_ts) {
      break;
    }

    pen_orders.pop_front();
    auto handle = pending.order_handle;
    Order *order = simulator_state.orders_storage.get(handle);
    if (order == nullptr) {
      continue;
    }
    simulator_state.pending_order_by_client_id.erase(order->client_id);
    // get appropriate orderbook
    auto book = std::as_const(*this).get_book(order->token_id);

    // Check if order crosses spread (taker)
    if (matching_engine.check_order_cross_spread(*order, book)) {
      if ((book.bid_depth && (*book.bid_depth).size() > 0) ||
          (book.ask_depth && (*book.ask_depth).size() > 0)) {
        std::vector<Fill> out_fills;
        if (book.bid_depth) {
          out_fills.reserve(out_fills.size() + book.bid_depth->size());
        }
        if (book.ask_depth) {
          out_fills.reserve(out_fills.size() + book.ask_depth->size());
        }
        matching_engine.try_taker_fill_with_depth(*order, book, exch_ts,
                                                  out_fills);

        for (const auto &fill : out_fills) {
          record_fill(fill, order);
        }
      } else {
        const bool is_buy = order->side == BID;
        const float fill_price = is_buy ? book.best_ask : book.best_bid;
        const float available_qty =
            is_buy ? book.best_ask_qty : book.best_bid_qty;
        const float fill_qty = std::min(order->qty_leaves, available_qty);

        if (fill_qty > 0.0F) {
          const float fee = matching_engine.calculate_taker_fee(fill_price,
                                                                fill_qty);
          Fill fill{
              .order_id = order->client_id,
              .token_id = order->token_id,
              .side = order->side,
              .price = fill_price,
              .qty = fill_qty,
              .fee = fee,
              .fill_type = FILL_TAKER,
              .ts = exch_ts,
          };

          order->qty_leaves -= fill_qty;
          order->filled_qty += fill_qty;
          if (order->filled_qty > 0.0F) {
            const float total_value =
                order->avg_fill_px * (order->filled_qty - fill_qty) +
                fill_price * fill_qty;
            order->avg_fill_px = total_value / order->filled_qty;
          }
          order->status =
              order->qty_leaves <= 0.0F ? STATUS_FILLED : STATUS_PARTIAL;
          order->last_update_ts = exch_ts;

          record_fill(fill, order);
        }
      }

      if (order->qty_leaves > 0) {
        // Partial fill - rest remainder
        order->status = STATUS_OPEN;

        // Remaining qty rest at front of the queue after taker partial
        if (matching_engine.has_queue_model()) {
          order->queue_state = matching_engine.queue_model()->new_order(0.0F);
        }

        add_open_order(handle);
      } else {
        simulator_state.filled_orders.push_back(handle);
      }
    } else {
      order->status = STATUS_OPEN;
      matching_engine.get_initial_queue_position(*order, book);
      add_open_order(handle);
    }
  }
}

bool Simulator::cancel_order(std::string &client_id, std::uint64_t local_ts) {
  auto pending_it = simulator_state.pending_order_by_client_id.find(client_id);
  if (pending_it != simulator_state.pending_order_by_client_id.end()) {
    auto handle = pending_it->second;
    Order *order = simulator_state.orders_storage.get(handle);
    if (order == nullptr) {
      simulator_state.pending_order_by_client_id.erase(pending_it);
      return false;
    }

    for (auto queued_submit_it = simulator_state.pending_orders.begin();
         queued_submit_it != simulator_state.pending_orders.end();
         ++queued_submit_it) {
      if (queued_submit_it->order_handle != handle) {
        continue;
      }

      order->status = STATUS_CANCELLED;
      order->last_update_ts = local_ts;
      simulator_state.cancelled_orders.push_back(handle);
      simulator_state.pending_orders.erase(queued_submit_it);
      simulator_state.pending_order_by_client_id.erase(pending_it);
      return true;
    }

    simulator_state.pending_order_by_client_id.erase(pending_it);
    return false;
  }

  auto it = simulator_state.open_order_by_client_id.find(client_id);
  if (it == simulator_state.open_order_by_client_id.end()) {
    return false;
  }

  auto handle = it->second;
  Order *order = simulator_state.orders_storage.get(handle);
  if (order == nullptr) {
    return false;
  }

  for (auto queued_submit_it = simulator_state.pending_orders.begin();
       queued_submit_it != simulator_state.pending_orders.end();
       ++queued_submit_it) {
    if (queued_submit_it->order_handle != handle) {
      continue;
    }

    order->status = STATUS_CANCELLED;
    order->last_update_ts = local_ts;
    simulator_state.cancelled_orders.push_back(handle);
    simulator_state.pending_orders.erase(queued_submit_it);
    remove_open_order(client_id);
    return true;
  }

  auto cancel_latency = latency_model
                            ? (*latency_model)->entry(local_ts, std::nullopt)
                            : 0U;

  simulator_state.pending_cancels.push_back(
      InflightCancelOrder{.order_handle = handle,
                          .client_id = client_id,
                          .arrival_ts = local_ts + cancel_latency,
                          .send_ts = local_ts});

  return true;
}

void Simulator::process_pending_cancels(std::uint64_t exch_ts) {
  auto &pen_can = simulator_state.pending_cancels;
  auto &order_storage = simulator_state.orders_storage;
  while (!pen_can.empty()) {
    auto &pending = pen_can.front();
    if (pending.arrival_ts > exch_ts) {
      break;
    }

    pen_can.pop_front();

    auto live_it = simulator_state.open_order_by_client_id.find(pending.client_id);
    if (live_it == simulator_state.open_order_by_client_id.end() ||
        live_it->second != pending.order_handle) {
      continue;
    }

    Order *order = order_storage.get(pending.order_handle);
    if (order != nullptr) {
      remove_open_order(order->client_id);
      order->status = STATUS_CANCELLED;
      order->last_update_ts = pending.arrival_ts;
      simulator_state.cancelled_orders.push_back(pending.order_handle);
    } else {
      return;
    }
  }
}

bool Simulator::is_cancel_pending(std::string &client_id) const {
  auto it = simulator_state.open_order_by_client_id.find(client_id);

  if (it != simulator_state.open_order_by_client_id.end()) {
    for (const auto &h : simulator_state.pending_cancels) {
      if (h.order_handle == it->second)
        return true;
    }
  }

  return false;
}

void Simulator::queue_fill_notification(Fill fill, std::optional<Order> order,
                                        std::uint64_t exch_ts) {
  auto response_latency = ::response_latency(latency_model, exch_ts);
  auto scheduled_ts = exch_ts + response_latency;

  InflightOrderFilled in;
  in.fill = fill;
  in.scheduled_ts = scheduled_ts;
  if (order) {
    auto live_it =
        simulator_state.open_order_by_client_id.find((*order).client_id);
    if (live_it != simulator_state.open_order_by_client_id.end()) {
      in.order_handle = live_it->second;
    } else {
      auto pending_it =
          simulator_state.pending_order_by_client_id.find((*order).client_id);
      if (pending_it != simulator_state.pending_order_by_client_id.end()) {
        in.order_handle = pending_it->second;
      } else {
        in.order_handle = std::nullopt;
      }
    }
  } else {
    in.order_handle = std::nullopt;
  }

  simulator_state.pending_fills.push_back(in);
}

void Simulator::deliver_pending_fills(std::uint64_t local_ts, IStrategy& strategy) {
    auto& pen_fills = simulator_state.pending_fills;
    while (!pen_fills.empty()) {
        auto& pending = pen_fills.front();
        
        // check if notification has "arrived" at strategy
        if (pending.scheduled_ts > local_ts) {
            break; 
        }
        
        strategy.on_fill(pending.fill);
        pen_fills.pop_front();
    }
}

void Simulator::update_market(const MarketEvent &event) {
    simulator_state.market_state.ts = event.exch_ts;
    
    if (event.ev & DEPTH_SNAPSHOT) {
        update_book_from_event(event);
    }
}

void Simulator::update_book_from_event(const MarketEvent& event) {    
  OrderBook* book = get_book(event.token_id);
  if (book == nullptr) {
    return;
  }

  book->ts = event.exch_ts;
    
  if (event.side == BID) {
      book->best_bid = static_cast<float>(event.px);
        book->best_bid_qty = static_cast<float>(event.qty);
    } else {
        book->best_ask = static_cast<float>(event.px);
        book->best_ask_qty = static_cast<float>(event.qty);
    }
} 

const OrderBook& Simulator::get_book(std::int8_t token_id) const {
    if (token_id == UP_TOKEN) {
        return simulator_state.market_state.up_book;
    } else {
        return simulator_state.market_state.down_book;
    }
}

OrderBook* Simulator::get_book(std::int8_t token_id) {
    if (token_id == UP_TOKEN) {
        return &simulator_state.market_state.up_book;
    } else {
        return &simulator_state.market_state.down_book;
    }
}

void Simulator::sync_depth_from_feed(const feed::BacktestFeedSession &session,
                                     std::uint64_t ts,
                                     std::int8_t token_id) {
    OrderBook* book = get_book(token_id);
    if (book == nullptr) {
        return;
    }

    std::vector<OrderBookLevel> bid_depth;
    std::vector<OrderBookLevel> ask_depth;

    for (std::size_t i = 0; i < session.depth_index().size(); ++i) {
        const auto& ref = session.depth_index()[i];
        if (ref.exch_ts != ts || ref.token_id != token_id) {
            continue;
        }

        const auto levels = session.levels_at(i);
        auto* target = ref.side == BID ? &bid_depth : &ask_depth;
        target->clear();
        target->reserve(levels.size());

        for (const auto& level : levels) {
            target->push_back(OrderBookLevel{
                .price = level.price,
                .qty = level.size,
            });
        }

        if (!levels.empty()) {
            if (ref.side == BID) {
                book->best_bid = levels.front().price;
                book->best_bid_qty = levels.front().size;
            } else {
                book->best_ask = levels.front().price;
                book->best_ask_qty = levels.front().size;
            }
        }
    }

    book->ts = ts;
    book->bid_depth = bid_depth.empty()
                          ? std::nullopt
                          : std::optional<std::vector<OrderBookLevel>>(
                                std::move(bid_depth));
    book->ask_depth = ask_depth.empty()
                          ? std::nullopt
                          : std::optional<std::vector<OrderBookLevel>>(
                                std::move(ask_depth));
}

void Simulator::reset(std::string& slug) {
    simulator_state.reset(slug);
    accountant.reset();
    
}

BacktestResult Simulator::run(feed::BacktestFeedSession &session,
                              IStrategy &strategy) {
  return run_simulation_loop(session, strategy, false, false);
}

BacktestResult Simulator::run_with_settlement(feed::BacktestFeedSession &session,
                                              IStrategy &strategy,
                                              bool up_wins) {
  return run_simulation_loop(session, strategy, true, up_wins);
}

BacktestResult Simulator::run_simulation_loop(feed::BacktestFeedSession &session,
                                   IStrategy &strategy, bool settle,
                                   bool up_wins) {
  const auto events = session.events();
  std::vector<Order> out_orders;
  std::vector<MarketEvent> event_batch;
  event_batch.reserve(1U);

  std::uint64_t start_ts = 0U;
  std::uint64_t end_ts = 0U;

  for (const auto &event : events) {
    const auto exch_ts = event.exch_ts;
    const auto local_ts = event.local_ts;

    if (start_ts == 0U) {
      start_ts = exch_ts;
    }
    end_ts = exch_ts;

    simulator_state.exch_time = exch_ts;
    simulator_state.local_time = local_ts;

    process_pending_orders(exch_ts, std::nullopt);
    check_fills(event);
    update_market(event);
    if (event.ev & DEPTH_SNAPSHOT) {
      sync_depth_from_feed(session, exch_ts, event.token_id);
    }
    process_pending_cancels(exch_ts);
    deliver_pending_fills(local_ts, strategy);

    event_batch.clear();
    event_batch.push_back(event);
    out_orders.clear();
    strategy.on_event(event_batch, simulator_state.market_state, out_orders);
    submit_strategy_orders(*this, strategy, local_ts, out_orders);

    simulator_state.event_count += 1U;
  }

  const float final_inventory_cost =
      accountant.up_cost_basis() + accountant.down_cost_basis();
  if (settle) {
    accountant.settle(up_wins, end_ts);
  }

  return build_result(simulator_state, accountant, up_wins,
                      final_inventory_cost, start_ts, end_ts);
}

std::vector<Fill> Simulator::check_fills(const MarketEvent &event) {
  std::vector<Fill> fills;
  if (!(event.ev & TRADE_INFERRED)) {
    return fills;
  }

  const auto token_it = simulator_state.open_orders_by_token.find(event.token_id);
  if (token_it == simulator_state.open_orders_by_token.end()) {
    return fills;
  }

  const auto passive_side = event.side == ASK ? BID : ASK;
  float remaining_qty = static_cast<float>(event.qty);
  const auto &book = std::as_const(*this).get_book(event.token_id);

  for (const auto &handle : token_it->second) {
    if (remaining_qty <= 0.0F) {
      break;
    }

    Order *order = simulator_state.orders_storage.get(handle);
    if (order == nullptr || order->status != STATUS_OPEN || order->side != passive_side) {
      continue;
    }

    const bool price_eligible =
        (passive_side == BID && order->price >= static_cast<float>(event.px)) ||
        (passive_side == ASK && order->price <= static_cast<float>(event.px));
    if (!price_eligible) {
      continue;
    }

    const float fill_qty = std::min(order->qty_leaves, remaining_qty);
    if (fill_qty <= 0.0F) {
      continue;
    }

    const float fee = matching_engine.calculate_maker_fee(order->price, fill_qty);
    Fill fill{
        .order_id = order->client_id,
        .token_id = order->token_id,
        .side = order->side,
        .price = static_cast<float>(event.px),
        .qty = fill_qty,
        .fee = fee,
        .fill_type = FILL_MAKER,
        .ts = event.exch_ts,
    };

    order->qty_leaves -= fill_qty;
    order->filled_qty += fill_qty;
    const float total_value =
        order->avg_fill_px * (order->filled_qty - fill_qty) + fill.price * fill_qty;
    order->avg_fill_px = order->filled_qty > 0.0F
                             ? total_value / order->filled_qty
                             : 0.0F;
    order->last_update_ts = event.exch_ts;

    if (order->qty_leaves <= 0.0F) {
      order->status = STATUS_FILLED;
      simulator_state.filled_orders.push_back(handle);
      remove_open_order(order->client_id);
    } else {
      order->status = STATUS_PARTIAL;
    }

    accountant.record_fill(fill);
    simulator_state.fills.push_back(fill);
    queue_fill_notification(fill, *order, event.exch_ts);
    fills.push_back(fill);
    remaining_qty -= fill_qty;
  }

  (void)book;
  return fills;
}

// void Simulator::set_depth_snapshots(const std::vector<Level>& snapshots) {
//     for (const auto& lvl : snapshots) {
        
//     }
// }

// void Simulator::sync_depth(std::uint64_t ts, std::int8_t token_id) {
//     if ()
// }
// 

// float qty_at_price(std::optional<Level> depth, float price, std::int8_t side,
//                   const OrderBook &order_book) {
//                       constexpr float tolerance = 1e-4;
//                       if (!depth) {
//                           if (side == BID) {
//                               return std::abs(price - order_book.best_bid) < tolerance ? order_book.best_bid_qty : 0.0F;
//                           }
                          
//                           return std::abs(price - order_book.best_ask) < tolerance ? order_book.best_ask_qty : 0.0F;
//                       }
                      
//                       if ()
//                   }

// void Simulator::update_queue_from_depth_change(std::int8_t token_id) {
    
// }
