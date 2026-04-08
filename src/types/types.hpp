#pragma once

#include "engines/polymarket/engine/accountant.hpp"
#include "util/util.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

constexpr std::int8_t DEPTH_SNAPSHOT = 1 << 6;
constexpr std::int8_t TRADE_INFERRED = 1 << 1;

constexpr std::int8_t STATUS_PENDING = 0;
constexpr std::int8_t STATUS_OPEN = 1;
constexpr std::int8_t STATUS_FILLED = 2;
constexpr std::int8_t STATUS_PARTIAL = 3;
constexpr std::int8_t STATUS_CANCELLED = 4;
constexpr std::int8_t MOVED_STATUS = -1; // related to system

/// Polymarket fee structure (as of 25/03/2026 UTC+7)
namespace PolymarketConfig {
constexpr float DEFAULT_TAKER_FEE =
    0.0156; // Following parabolic curve base on price, max effective rate at
            // price = 0.5 (1.56%)
constexpr float DEFAULT_MAKER_FEE = 0.0;      // Makers pay no fee
constexpr float DEFAULT_MAKER_REBATE = 0.001; // 0.1% of daily trading volume

constexpr float PRICE_MIN = 0.0;
constexpr float PRICE_MAX = 1.0;
constexpr float MIN_TICK_SIZE = 0.001; // Minimum price increment (0.1 cent)
} // namespace PolymarketConfig

constexpr std::uint32_t DEFAULT_WORKER_THREADS_NUM = 4;

namespace PolymarketApiSchemas {
struct MarketItem {
  std::string id;
  std::string conditionId;
};

struct PolymarketResponse {
  std::string id;
  std::vector<MarketItem> markets;
};

struct Trade {
  std::string proxyWallet;
  std::string side;
  std::string asset;
  std::string conditionId;
  float size;
  float price;
  std::uint64_t timestamp;
  std::string name;
  std::string transactionHash;
};
} // namespace PolymarketApiSchemas

namespace PolyBacktestApiSchemas {
struct Market {
  std::string market_id;
  std::string event_id;
  std::string slug;
  std::string condition_id;
  std::string market_type;
  std::string start_time;
  std::string end_time;
  std::string clob_token_up;
  std::string clob_token_down;
  std::string resolved_at;
  std::string created_at;
  std::string updated_at;
};

struct Level {
  float price;
  float size;
};

/// IOrderBook type, use for mapping in JSON
struct IOrderBook {
  std::vector<Level> bids;
  std::vector<Level> asks;
};

struct SnapshotInner {
  std::uint32_t id;
  std::string time;
  std::string market_id;
  float btc_price;
  float price_up;
  float price_down;
  IOrderBook orderbook_up;
  IOrderBook orderbook_down;
};

struct SnapshotsResponse {
  Market market;
  std::vector<SnapshotInner> snapshots;
  std::uint32_t total;
  std::uint32_t limit;
  std::uint32_t offset;
};
} // namespace PolyBacktestApiSchemas

enum class DataSource {
  Polybacktest,
  PolymarketData,
  PolymarketGamma,
  PolymarketCLOB,
};

namespace HistoricalScale {
constexpr auto RETENTIAL_DURATION_DAYS = std::chrono::days(31);
constexpr std::uint16_t MAX_OFFSET_CAPACITY = 3000;
} // namespace HistoricalScale

namespace KaroBTCoreData {
enum MarketEventType : std::uint16_t {
  NONE = 0,
  DEPTH_EVENT = 1u << 0,
  TRADE_EVENT = 1u << 1,
  EXCHANGE_EVENT = 1u << 2,
  LOCAL_EVENT = 1u << 3,
  BUY_EVENT = 1u << 4,
  SELL_EVENT = 1u << 5,
  SNAPSHOT_EVENT = 1u << 6,
  CLEAR_EVENT = 1u << 7,
};

inline std::uint16_t operator|(MarketEventType lhs, MarketEventType rhs) {
  return static_cast<std::uint16_t>(lhs) | static_cast<std::uint16_t>(rhs);
}

struct InstrumentId {
  char market_id[256];
  char asset_id[256];
};

// Type of market event constructed from response api
struct alignas(32) MarketEvent {
  InstrumentId instrument_id;
  std::uint64_t exch_ts;
  std::uint64_t local_ts;
  std::uint64_t order_id;
  std::uint64_t ival;
  double px;
  double qty;
  double fval;
  std::uint16_t ev;
  std::int8_t side;
  std::int8_t token_id; // UP or DOWN
  char pad_[4];         // 4 bytes pad
};

// Type of market event to written into file
#pragma pack(push, 1)
struct WiredMarketEventMeta {
    InstrumentId instrument_id;
};
#pragma pack(pop)

#pragma pack(push, 1)
struct WiredMarketEvent {
  std::uint64_t exch_ts;
  std::uint64_t local_ts;
  std::uint64_t order_id;
  std::uint64_t ival;
  double px;
  double qty;
  double fval;
  std::uint16_t ev;
  std::int8_t side;
  std::int8_t token_id; // UP or DOWN
  char pad_[4];         // 4 bytes pad
};
#pragma pack(pop)

inline MarketEvent decode(const WiredMarketEvent &w, const WiredMarketEventMeta& w_meta) {
  MarketEvent e;
  std::memcpy(&e.instrument_id, &w_meta.instrument_id, sizeof(InstrumentId));
  e.exch_ts = w.exch_ts;
  e.local_ts = w.local_ts;
  e.order_id = w.order_id;
  e.ival = w.ival;

  e.px = w.px;
  e.qty = w.qty;
  e.fval = w.fval;

  e.ev = w.ev;
  e.side = w.side;
  e.token_id = w.token_id;

  return e;
}
} // namespace KaroBTCoreData

struct EpochRange {
  std::uint64_t start_seconds;
  std::uint64_t end_seconds;
};

struct WorkerFetchPlan {
  std::vector<std::uint64_t> start_epochs;
  EpochRange epoch_range;
  EpochRange fetch_range;
  std::filesystem::path output_path;
};

namespace EngineTypes {
constexpr float DEFAULT_BASIS_POINT = 10000.0;
constexpr float DEFAULT_PRICE_EST = 0.0001;

struct Fill {
  std::uint64_t ts;
  std::string order_id;
  float price;
  float qty;
  float fee;
  std::int8_t token_id;
  std::int8_t fill_type;
  std::int8_t side;
};

struct alignas(64) AccountantStats {
  float up_quatity;
  float down_quantity;
  float up_avg_price;
  float down_avg_price;
  float realized_pnl;
  float total_fees;
  float maker_fees;
  float taker_fees;
  float num_fills;
  float cash;
};

struct AccountingHistory {
  std::uint64_t ts;
  float up_qty;
  float down_qty;
  float cash;
};

/// Queue state for one order at one price level
struct QueuePos {
  float front_q_qty = 0.0;
  float cum_trade_qty = 0.0;
};

inline bool is_filled(const QueuePos &pos) { return pos.front_q_qty <= 0.0; }

struct Order {
  float price;
  float qty_orig;
  float qty_leaves;
  std::string client_id;
  std::int8_t token_id;
  std::int8_t side;
  std::int8_t status = STATUS_PENDING;
  std::uint64_t submit_ts = 0;
  std::uint64_t entry_ts = 0;
  std::uint64_t last_update_ts = 0;
  float filled_qty = 0.0;
  float avg_fill_px = 0.0;
  std::optional<QueuePos> queue_state = std::nullopt;

  bool is_buy() const { return side == BID; }

  bool is_sell() const { return side == ASK; }

  /// Check whether an order can be filled
  bool is_active() const {
    switch (status) {
    case STATUS_PENDING:
    case STATUS_OPEN:
    case STATUS_PARTIAL:
      return true;
    default:
      return false;
    }
  }

  /// Check if the order lifecycle is completed
  bool is_done() const {
    switch (status) {
    case STATUS_FILLED:
    case STATUS_CANCELLED:
      return true;
    default:
      return false;
    }
  }

  /// Get quantities of orders in front of queue
  float front_q_qty() const {
    if (!queue_state) {
      return 0.0;
    }

    return queue_state->front_q_qty;
  }

  /// Check if order has dual-path queue state initialized
  bool has_queue_state() const { return queue_state.has_value(); }
};

/// Result of matching attempt
struct MatchResult {
  bool filled;
  std::optional<Fill> fill = std::nullopt;
  float remaining_qty = 0.0;
  float slippage = 0.0;
};

struct OrderBookLevel {
  float price = 0.0;
  float qty = 0.0;
};

/// Orderbook snapshot for a single token/instrument
struct OrderBook {
  std::uint64_t token_id = 0;
  std::uint64_t ts = 0;
  float best_bid = 0.0;
  float best_bid_qty = 0.0;
  float best_ask = 0.0;
  float best_ask_qty = 0.0;
  std::optional<std::vector<OrderBookLevel>> bid_depth = std::nullopt;
  std::optional<std::vector<OrderBookLevel>> ask_depth = std::nullopt;

  float mid() const {
    const bool has_bid = best_bid > 0.0F;
    const bool has_ask = best_ask < 1.0F;

    if (has_bid && has_ask) {
      return (best_bid + best_ask) / 2.0F;
    }
    if (has_bid) {
      return std::min(best_bid + 0.01F, 1.0F);
    }
    if (has_ask) {
      return std::max(best_ask - 0.01F, 0.0F);
    }
    return 0.5F;
  }

  float spread() const { return best_ask - best_bid; }

  float spread_bps() const {
    const float mid_price = mid();
    if (mid_price <= 0.0F) {
      return 0.0F;
    }

    return (spread() / mid_price) * DEFAULT_BASIS_POINT;
  }

  float get_qty_at_price(float price, std::int8_t side) const {
    const auto &depth = side == BID ? bid_depth : ask_depth;

    if (!depth || depth->empty()) {
      if (side > 0) {
        return price == best_bid ? best_bid_qty : 0.0F;
      }
      return price == best_ask ? best_ask_qty : 0.0F;
    }

    for (const auto &level : *depth) {
      if (std::abs(level.price - price) < DEFAULT_PRICE_EST) {
        return level.qty;
      }
    }

    return 0.0F;
  }

  float get_total_depth(std::int8_t side) const {
    auto depth = side == BID ? bid_depth : ask_depth;

    if (!depth || depth->empty()) {
      return side == BID ? best_bid_qty : best_ask_qty;
    }
    auto sum = 0.0F;
    for (const auto &lvl : *depth) {
      sum += lvl.qty;
    }
    return sum;
  }
};

/// Combined market state for UP/DOWN pair of a polymarket event (non-negrisk)
///
/// Provide unified view of the binary option market
struct MarketState {
  std::uint64_t ts;
  std::string slug;
  OrderBook up_book{static_cast<std::uint64_t>(UP_TOKEN), 0};
  OrderBook down_book{static_cast<std::uint64_t>(DOWN_TOKEN), 0};

  float up_mid() const { return up_book.mid(); }

  float down_mid() const { return down_book.mid(); }
};

/// An order is waiting for the exchange to response after submit
struct InflightSubmitOrder {
  core::gen_handle<Order> order_handle;
  std::uint64_t arrival_ts; // time when order arrive to the exchange
};

/// An order is waiting for exchange to cancel after cancel signal
struct InflightCancelOrder {
  core::gen_handle<Order> order_handle;
  std::string client_id;
  std::uint64_t arrival_ts; // when cancel arrives at exchange
  std::uint64_t send_ts;    // when strategy sent the cancel signal
};

/// Fill notification waiting to be delivered to strategy
struct InflightOrderFilled {
  Fill fill;
  std::optional<core::gen_handle<Order>> order_handle; // Associate order
  std::uint64_t scheduled_ts; // when notification arrives at strategy (exch_ts
                              // + response latency)
};

struct BacktestResult {
  std::string slug;
  std::string outcome;

  // PnL
  float total_pnl = 0.0F;
  float realized_pnl = 0.0F;
  float unrealized_pnl = 0.0F;
  float total_fees = 0.0F;
  float maker_fees = 0.0F;
  float taker_fees = 0.0F;
  float _net_pnl = 0.0F;

  // after settlement
  float trading_pnl = 0.0F;
  float settlement_pnl = 0.0F;

  // Trade stats
  std::uint32_t num_trades = 0;
  std::uint32_t num_maker_fills = 0;
  std::uint32_t num_taker_fills = 0;
  std::uint32_t num_buys = 0;
  std::uint32_t num_sells = 0;
  float total_volumes = 0.0F;
  float avg_trade_size = 0.0F;
  std::uint32_t orders_submitted = 0;
  std::uint32_t orders_cancelled = 0;
  std::uint32_t orders_filled = 0;
  float submitted_volume = 0.0F;
  float filled_volumes = 0.0F;

  // Inventory metrics
  float max_up_positions = 0.0F;     // Peak UP token holding
  float max_down_positions = 0.0F;   // Peak DOWN token holding
  float max_capital_deployed = 0.0F; // Peak capital in positions
  float final_inventory_cost = 0.0F; // cost basis of inventory at settlement
  float exposure_ratio = 0.0F;       // percentage of time with open position

  // Time
  std::uint64_t start_ts = 0;
  std::uint64_t end_ts = 0;
  std::uint64_t duration_ts = 0;

  float gross_pnl() { return trading_pnl * settlement_pnl; }

  float net_pnl() {
    if (_net_pnl != 0.0F) {
      return _net_pnl;
    }
    return gross_pnl() - total_fees;
  }

  bool is_profitable() { return _net_pnl > 0; }
};
} // namespace EngineTypes
