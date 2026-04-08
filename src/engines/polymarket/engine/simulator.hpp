#pragma once

#include "engines/polymarket/engine/accountant.hpp"
#include "engines/polymarket/engine/latency.hpp"
#include "engines/polymarket/engine/matching.hpp"
#include "strategies/polymarket/strategy.hpp"
#include "types/types.hpp"
#include "util/util.hpp"
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace feed {
class BacktestFeedSession;
}

using MarketState = EngineTypes::MarketState;
using InflightSubmitOrder = EngineTypes::InflightSubmitOrder;
using InflightCancelOrder = EngineTypes::InflightCancelOrder;
using InflightOrderFilled = EngineTypes::InflightOrderFilled;
using Order = EngineTypes::Order;
using Fill = EngineTypes::Fill;
using BacktestResult = EngineTypes::BacktestResult;
using MarketEvent = KaroBTCoreData::MarketEvent;
using Level = PolyBacktestApiSchemas::Level;
using OrderBookLevel = EngineTypes::OrderBookLevel;

struct SimulatorState {
  // Timestamps (nanoseconds)
  std::uint64_t exch_time = 0;
  std::uint64_t local_time = 0;

  // Market state
  MarketState market_state;

  // Order managment
  std::deque<InflightSubmitOrder> pending_orders;
  std::deque<InflightCancelOrder> pending_cancels;
  std::deque<InflightOrderFilled> pending_fills;

  core::generation_vec<Order> orders_storage;

  // Orders that have been submitted but have not yet arrived at the exchange.
  std::map<std::string, core::gen_handle<Order>> pending_order_by_client_id;
  // Orders that are live at the exchange.
  std::map<std::string, core::gen_handle<Order>> open_order_by_client_id;
  std::unordered_map<std::int8_t, std::vector<core::gen_handle<Order>>>
      open_orders_by_token;
  std::unordered_map<
      std::int8_t,
      std::unordered_map<std::int8_t,
                         std::unordered_map<std::int64_t,
                                            std::vector<core::gen_handle<Order>>>>>
      open_orders_by_token_price;

  std::vector<core::gen_handle<Order>> filled_orders;
  std::vector<core::gen_handle<Order>> cancelled_orders;
  std::vector<Fill>
      adverse_fills; // track orders that were filled while cancel was in flight

  // Fill history
  std::vector<Fill> fills;

  // Counter
  std::uint32_t event_count = 0;
  std::uint32_t order_count = 0;
  float submitted_volume = 0.0F;
  
  // Reset simulator state
  void reset(std::string& slug) {
      exch_time = 0;
      local_time = 0;
      market_state = MarketState {
          .slug = slug,
          .ts = 0
      };
      pending_orders.clear();
      pending_cancels.clear();
      pending_fills.clear();
      
      pending_order_by_client_id.clear();
      open_order_by_client_id.clear();
      open_orders_by_token.clear();
      open_orders_by_token_price.clear();
      orders_storage.clear();
      
      filled_orders.clear();
      cancelled_orders.clear();
      adverse_fills.clear();
      fills.clear();
      event_count = 0;
      order_count = 0;
      submitted_volume = 0.0F;
  }
};

class Simulator {
private:
  SimulatorState simulator_state;
  Accountant accountant;
  std::optional<std::unique_ptr<ILatencyModel>> latency_model;
  MatchingEngine matching_engine;

public:
  BacktestResult run(feed::BacktestFeedSession &session, IStrategy &strategy);
  BacktestResult run_with_settlement(feed::BacktestFeedSession &session,
                                     IStrategy &strategy, bool up_wins);
  
  void reset(std::string& slug);
  const SimulatorState &state() const;
  void add_open_order(core::gen_handle<Order> handle);
  std::optional<Order> remove_open_order(const std::string &client_id);
  std::optional<std::string> submit_order(Order order, std::uint64_t submit_ts);

  /// Cancel an open order with latency simulation
  ///
  /// Args:
  ///   - client_id: Order ID to cancel
  ///   - local_ts: Local timestamp when strategy send cancel signal
  /// 
  /// Return:
  ///   - true if cancel was queued (order exists)
  bool cancel_order(std::string &client_id, std::uint64_t local_ts);

  /// Process orders that have arrived at exchange
  ///
  /// Order transition from PENDING to either:
  ///   - OPEN (resting in book as maker)
  ///   - FILLED (crossed spread as taker)
  ///
  /// Args:
  ///   - exch_ts: current exchange timestamp
  ///   - strategy: strategy to notify on fills (optional)
  void process_pending_orders(std::uint64_t exch_ts,
                              std::optional<IStrategy *> strategy);
  
  /// Process cancel requests that have arrived at exchange
  /// This is called AFTER checking fills, so orders may have been filled while cancel was in flight
  /// 
  /// Args:
  ///   - exch_ts: Current exchange timestamp
  void process_pending_cancels(std::uint64_t exch_ts);
  
  bool is_cancel_pending(std::string &client_id) const;
  
  /// Queue fill notification with repsonse latency
  /// Models the time it takes for fill notification to traval from exchange to strategy algortihm 
  /// 
  /// Args:
  ///   - fill: the fill that occured
  ///   - order: associated orders
  ///   - exch_ts: exchange timestamp when fill occured
  void queue_fill_notification(Fill fill, std::optional<Order> order,
                               std::uint64_t exch_ts);
  
  /// Deliver pending fill notifications that have arrived at strategy
  /// 
  /// Args:
  ///   - local_ts: current local timestamp
  ///   - strategy: strategy to notify
  void deliver_pending_fills(std::uint64_t local_ts, IStrategy &strategy);
  
  /// Update market state from event
  /// 
  /// Args:
  ///   - event: MarketEvent
  void update_market(const MarketEvent &event);
  
  /// Update order book from depth snapshot event
  /// 
  /// Each DEPTH_SNAPSHOT event represents the CURRENT best level
  /// Always update because the event IS the new best bid/ask (from market event stream) 
  void update_book_from_event(const MarketEvent &event);
  
  // Get orderbook for token
  const OrderBook &get_book(std::int8_t token_id) const;
  OrderBook* get_book(std::int8_t token_id);
  
  /// Sync full depth from depth snapshot to Orderbook
  /// 
  /// Args:
  ///   - ts: current timestamp
  ///   - token_id: token to update
  void sync_depth_from_feed(const feed::BacktestFeedSession &session,
                            std::uint64_t ts, std::int8_t token_id);
  
  /// Set full order book depth snapshots for enhanced simulation
  /// 
  /// Depth is set when:
  ///   - queue position is looked up from actual depth at order price
  ///   - taker orders walk through depth for (somewhat) realistic slippage
  void set_depth_snapshots(const std::vector<Level>& snapshots);
  
  float qty_at_price(std::optional<Level> depth, float price, std::int8_t side,
                    const OrderBook &order_book);
  void update_queue_from_depth_change(std::int8_t token_id);

private:
  BacktestResult run_simulation_loop(feed::BacktestFeedSession &session,
                          IStrategy &strategy, bool settle, bool up_wins);
  std::vector<Fill> check_fills(const MarketEvent &event);
};
