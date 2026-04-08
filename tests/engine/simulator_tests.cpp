#include "engines/polymarket/engine/simulator.hpp"

#include "engines/polymarket/feed/feed.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct TempPathGuard {
  std::filesystem::path path;

  ~TempPathGuard() {
    if (!path.empty()) {
      std::error_code error;
      std::filesystem::remove_all(path, error);
    }
  }
};

std::filesystem::path make_temp_path(std::string_view prefix) {
  const auto unique_name = std::string(prefix) + "-" +
                           std::to_string(std::chrono::steady_clock::now()
                                              .time_since_epoch()
                                              .count()) +
                           ".bin";
  return std::filesystem::temp_directory_path() / unique_name;
}

KaroBTCoreData::InstrumentId make_instrument_id(std::string_view market_id,
                                                std::string_view asset_id) {
  KaroBTCoreData::InstrumentId instrument_id{};
  std::strncpy(instrument_id.market_id, market_id.data(),
               sizeof(instrument_id.market_id) - 1U);
  std::strncpy(instrument_id.asset_id, asset_id.data(),
               sizeof(instrument_id.asset_id) - 1U);
  return instrument_id;
}

KaroBTCoreData::MarketEvent make_snapshot_event(std::uint64_t exch_ts,
                                                std::int8_t side,
                                                std::int8_t token_id,
                                                double px, double qty) {
  return KaroBTCoreData::MarketEvent{
      .instrument_id = make_instrument_id("condition-1", "token-up"),
      .exch_ts = exch_ts,
      .local_ts = exch_ts + 100U,
      .order_id = 0U,
      .ival = 0U,
      .px = px,
      .qty = qty,
      .fval = 0.0,
      .ev = static_cast<std::uint16_t>(KaroBTCoreData::SNAPSHOT_EVENT |
                                       KaroBTCoreData::DEPTH_EVENT |
                                       (side == BID ? KaroBTCoreData::BUY_EVENT
                                                    : KaroBTCoreData::SELL_EVENT)),
      .side = side,
      .token_id = token_id,
  };
}

KaroBTCoreData::MarketEvent make_trade_event(std::uint64_t exch_ts,
                                             std::int8_t side,
                                             std::int8_t token_id,
                                             double px, double qty) {
  return KaroBTCoreData::MarketEvent{
      .instrument_id = make_instrument_id("condition-1", "token-up"),
      .exch_ts = exch_ts,
      .local_ts = exch_ts + 100U,
      .order_id = 0U,
      .ival = 0U,
      .px = px,
      .qty = qty,
      .fval = 0.0,
      .ev = static_cast<std::uint16_t>(KaroBTCoreData::TRADE_EVENT |
                                       (side == BID ? KaroBTCoreData::BUY_EVENT
                                                    : KaroBTCoreData::SELL_EVENT)),
      .side = side,
      .token_id = token_id,
  };
}

struct SessionFixture {
  TempPathGuard events_path{.path = make_temp_path("sim-events")};
  TempPathGuard depth_path{.path = make_temp_path("sim-depth")};
  const std::vector<KaroBTCoreData::MarketEvent> events{
      make_snapshot_event(1000U, BID, UP_TOKEN, 0.45, 3.0),
      make_snapshot_event(1000U, ASK, UP_TOKEN, 0.55, 2.0),
  };
  const std::vector<feed::DepthSnapshotRef> snapshot_refs{
      feed::DepthSnapshotRef{
          .exch_ts = 1000U,
          .token_id = UP_TOKEN,
          .side = BID,
          .reserved = 0U,
          .levels_offset = 0U,
          .levels_count = 2U,
          .flags = 0U,
      },
      feed::DepthSnapshotRef{
          .exch_ts = 1000U,
          .token_id = UP_TOKEN,
          .side = ASK,
          .reserved = 0U,
          .levels_offset = 2U,
          .levels_count = 2U,
          .flags = 0U,
      },
  };
  const std::vector<feed::WiredLevel> levels{
      {.price = 0.45f, .size = 3.0f},
      {.price = 0.44f, .size = 1.0f},
      {.price = 0.55f, .size = 2.0f},
      {.price = 0.56f, .size = 1.5f},
  };

  feed::BacktestFeedSession open() const {
    feed::write_event_artifact(events_path.path, events);
    feed::write_depth_artifact(depth_path.path, snapshot_refs, levels);
    return feed::BacktestFeedSession(
        feed::open_event_artifact(events_path.path),
        feed::open_depth_artifact(depth_path.path));
  }
};

class SequencedStrategy final : public IStrategy {
public:
  std::vector<std::string> callbacks;
  std::vector<std::uint64_t> seen_event_timestamps;
  std::vector<std::uint64_t> seen_fill_timestamps;
  bool emitted_buy = false;
  bool emitted_sell = false;

  void on_event(const std::vector<MarketEvent> &events,
                EngineTypes::MarketState &market_state,
                std::vector<Order> &out_orders) override {
    (void)market_state;
    assert(events.size() == 1U);
    callbacks.push_back("event:" + std::to_string(events.front().exch_ts));
    seen_event_timestamps.push_back(events.front().exch_ts);

    if (!emitted_buy) {
      out_orders.push_back(Order{
          .price = 0.60f,
          .qty_orig = 1.0f,
          .qty_leaves = 1.0f,
          .client_id = "buy-1",
          .token_id = UP_TOKEN,
          .side = BID,
      });
      emitted_buy = true;
      return;
    }

    if (!emitted_sell && seen_fill_timestamps.size() >= 1U) {
      out_orders.push_back(Order{
          .price = 0.40f,
          .qty_orig = 1.0f,
          .qty_leaves = 1.0f,
          .client_id = "sell-1",
          .token_id = UP_TOKEN,
          .side = ASK,
      });
      emitted_sell = true;
    }
  }

  void on_fill(const EngineTypes::Fill &fill) override {
    callbacks.push_back("fill:" + std::to_string(fill.ts));
    seen_fill_timestamps.push_back(fill.ts);
  }

  void on_order_update(const Order &order) override { (void)order; }
};

class MakerFillStrategy final : public IStrategy {
public:
  std::vector<std::string> callbacks;
  std::vector<std::uint64_t> seen_fill_timestamps;
  bool emitted_bid = false;

  void on_event(const std::vector<MarketEvent> &events,
                EngineTypes::MarketState &market_state,
                std::vector<Order> &out_orders) override {
    (void)market_state;
    assert(events.size() == 1U);
    callbacks.push_back("event:" + std::to_string(events.front().exch_ts));

    if (!emitted_bid) {
      out_orders.push_back(Order{
          .price = 0.47f,
          .qty_orig = 1.0f,
          .qty_leaves = 1.0f,
          .client_id = "maker-bid-1",
          .token_id = UP_TOKEN,
          .side = BID,
      });
      emitted_bid = true;
    }
  }

  void on_fill(const EngineTypes::Fill &fill) override {
    callbacks.push_back("fill:" + std::to_string(fill.ts));
    seen_fill_timestamps.push_back(fill.ts);
  }

  void on_order_update(const Order &order) override { (void)order; }
};

void test_sync_depth_from_feed_rebuilds_book_for_token() {
  SessionFixture fixture;
  auto session = fixture.open();
  Simulator simulator;

  simulator.sync_depth_from_feed(session, 1000U, UP_TOKEN);

  const auto &book = std::as_const(simulator).get_book(UP_TOKEN);
  assert(book.bid_depth);
  assert(book.ask_depth);
  assert(book.bid_depth->size() == 2U);
  assert(book.ask_depth->size() == 2U);
  assert(book.best_bid == 0.45f);
  assert(book.best_ask == 0.55f);
  assert(book.get_qty_at_price(0.44f, BID) == 1.0f);
  assert(book.get_qty_at_price(0.56f, ASK) == 1.5f);
}

void test_sync_depth_from_feed_enables_taker_walks() {
  SessionFixture fixture;
  auto session = fixture.open();
  Simulator simulator;
  MatchingEngine matching_engine;

  simulator.sync_depth_from_feed(session, 1000U, UP_TOKEN);

  Order order{
      .price = 0.56f,
      .qty_orig = 3.0f,
      .qty_leaves = 3.0f,
      .client_id = "order-1",
      .token_id = UP_TOKEN,
      .side = BID,
  };
  std::vector<Fill> fills;

  matching_engine.try_taker_fill_with_depth(
      order, std::as_const(simulator).get_book(UP_TOKEN), 1000U, fills);

  assert(fills.size() == 2U);
  assert(fills[0].price == 0.55f);
  assert(fills[0].qty == 2.0f);
  assert(fills[1].price == 0.56f);
  assert(fills[1].qty == 1.0f);
}

void test_submit_order_accepts_fresh_order_for_processing() {
  Simulator simulator;
  std::string slug = "btc-updown-15m";
  simulator.reset(slug);

  Order order{
      .price = 0.60f,
      .qty_orig = 1.0f,
      .qty_leaves = 1.0f,
      .client_id = "order-1",
      .token_id = UP_TOKEN,
      .side = BID,
  };

  const auto accepted = simulator.submit_order(order, 1000U);

  assert(accepted.has_value());
  assert(*accepted == "order-1");

  const auto &state = simulator.state();
  assert(state.order_count == 1U);
  assert(state.submitted_volume == 1.0F);
  assert(state.pending_orders.size() == 1U);
  assert(state.pending_order_by_client_id.count("order-1") == 1U);
  assert(state.open_order_by_client_id.count("order-1") == 0U);

  const auto handle = state.pending_orders.front().order_handle;
  const auto *stored = state.orders_storage.get(handle);
  assert(stored != nullptr);
  assert(stored->client_id == "order-1");
  assert(stored->submit_ts == 1000U);
  assert(stored->entry_ts == 1000U);
  assert(stored->status == STATUS_PENDING);
}

void test_run_with_settlement_processes_orders_in_event_order() {
  TempPathGuard events_path{.path = make_temp_path("sim-run-events")};
  TempPathGuard depth_path{.path = make_temp_path("sim-run-depth")};
  const std::vector<KaroBTCoreData::MarketEvent> events{
      make_snapshot_event(1000U, ASK, UP_TOKEN, 0.50, 2.0),
      make_snapshot_event(2000U, BID, UP_TOKEN, 0.46, 3.0),
      make_trade_event(3000U, ASK, UP_TOKEN, 0.47, 1.0),
  };
  const std::vector<feed::DepthSnapshotRef> snapshot_refs{
      feed::DepthSnapshotRef{
          .exch_ts = 1000U,
          .token_id = UP_TOKEN,
          .side = BID,
          .reserved = 0U,
          .levels_offset = 0U,
          .levels_count = 2U,
          .flags = 0U,
      },
      feed::DepthSnapshotRef{
          .exch_ts = 1000U,
          .token_id = UP_TOKEN,
          .side = ASK,
          .reserved = 0U,
          .levels_offset = 2U,
          .levels_count = 2U,
          .flags = 0U,
      },
      feed::DepthSnapshotRef{
          .exch_ts = 2000U,
          .token_id = UP_TOKEN,
          .side = BID,
          .reserved = 0U,
          .levels_offset = 4U,
          .levels_count = 2U,
          .flags = 0U,
      },
      feed::DepthSnapshotRef{
          .exch_ts = 2000U,
          .token_id = UP_TOKEN,
          .side = ASK,
          .reserved = 0U,
          .levels_offset = 6U,
          .levels_count = 2U,
          .flags = 0U,
      },
  };
  const std::vector<feed::WiredLevel> levels{
      {.price = 0.45f, .size = 3.0f},
      {.price = 0.44f, .size = 1.0f},
      {.price = 0.50f, .size = 2.0f},
      {.price = 0.51f, .size = 1.5f},
      {.price = 0.46f, .size = 3.0f},
      {.price = 0.45f, .size = 1.0f},
      {.price = 0.55f, .size = 2.0f},
      {.price = 0.56f, .size = 1.5f},
  };

  feed::write_event_artifact(events_path.path, events);
  feed::write_depth_artifact(depth_path.path, snapshot_refs, levels);
  auto session =
      feed::BacktestFeedSession(feed::open_event_artifact(events_path.path),
                                feed::open_depth_artifact(depth_path.path));

  SequencedStrategy strategy;
  Simulator simulator;
  std::string slug = "btc-updown-15m";
  simulator.reset(slug);

  const auto result = simulator.run_with_settlement(session, strategy, true);

  assert((strategy.seen_event_timestamps ==
          std::vector<std::uint64_t>{1000U, 2000U, 3000U}));
  assert((strategy.seen_fill_timestamps ==
          std::vector<std::uint64_t>{2000U, 3000U}));
  assert(result.orders_submitted == 2U);
  assert(result.num_trades == 2U);
  assert(result.orders_filled == 2U);
  assert(result.num_buys == 1U);
  assert(result.num_sells == 1U);
  assert(result.start_ts == 1000U);
  assert(result.end_ts == 3000U);
  assert(result.duration_ts == 2000U);
  assert(result.outcome == "UP");
  assert(std::abs(result.trading_pnl + 0.04F) < 1e-5F);
  assert(std::abs(result.settlement_pnl) < 1e-5F);
  assert(std::abs(result.total_pnl + 0.04F) < 1e-5F);

  const auto &book = std::as_const(simulator).get_book(UP_TOKEN);
  assert(book.bid_depth);
  assert(book.ask_depth);
  assert(book.best_bid == 0.46f);
  assert(book.best_ask == 0.55f);
}

void test_run_with_settlement_records_maker_fill_from_trade_event() {
  TempPathGuard events_path{.path = make_temp_path("sim-maker-events")};
  TempPathGuard depth_path{.path = make_temp_path("sim-maker-depth")};
  const std::vector<KaroBTCoreData::MarketEvent> events{
      make_snapshot_event(1000U, BID, UP_TOKEN, 0.46, 3.0),
      make_snapshot_event(1000U, ASK, UP_TOKEN, 0.50, 2.0),
      make_trade_event(2000U, ASK, UP_TOKEN, 0.47, 1.0),
  };
  const std::vector<feed::DepthSnapshotRef> snapshot_refs{
      feed::DepthSnapshotRef{
          .exch_ts = 1000U,
          .token_id = UP_TOKEN,
          .side = BID,
          .reserved = 0U,
          .levels_offset = 0U,
          .levels_count = 2U,
          .flags = 0U,
      },
      feed::DepthSnapshotRef{
          .exch_ts = 1000U,
          .token_id = UP_TOKEN,
          .side = ASK,
          .reserved = 0U,
          .levels_offset = 2U,
          .levels_count = 2U,
          .flags = 0U,
      },
  };
  const std::vector<feed::WiredLevel> levels{
      {.price = 0.46f, .size = 3.0f},
      {.price = 0.45f, .size = 1.0f},
      {.price = 0.50f, .size = 2.0f},
      {.price = 0.51f, .size = 1.5f},
  };

  feed::write_event_artifact(events_path.path, events);
  feed::write_depth_artifact(depth_path.path, snapshot_refs, levels);
  auto session =
      feed::BacktestFeedSession(feed::open_event_artifact(events_path.path),
                                feed::open_depth_artifact(depth_path.path));

  MakerFillStrategy strategy;
  Simulator simulator;
  std::string slug = "btc-updown-15m";
  simulator.reset(slug);

  const auto result = simulator.run_with_settlement(session, strategy, true);

  assert(result.num_trades == 1U);
  assert(result.num_maker_fills == 1U);
  assert(result.num_taker_fills == 0U);
  assert(result.orders_filled == 1U);
  assert(result.num_buys == 1U);
  assert(result.num_sells == 0U);
  assert(std::abs(result.trading_pnl) < 1e-5F);
  assert(std::abs(result.settlement_pnl - 0.53F) < 1e-5F);
  assert(std::abs(result.total_pnl - 0.53F) < 1e-5F);
  assert((strategy.seen_fill_timestamps == std::vector<std::uint64_t>{2000U}));

  const auto &book = std::as_const(simulator).get_book(UP_TOKEN);
  assert(book.bid_depth);
  assert(book.ask_depth);
  assert(book.best_bid == 0.46f);
  assert(book.best_ask == 0.50f);
}

} // namespace

int main() {
  test_sync_depth_from_feed_rebuilds_book_for_token();
  test_sync_depth_from_feed_enables_taker_walks();
  test_submit_order_accepts_fresh_order_for_processing();
  test_run_with_settlement_processes_orders_in_event_order();
  test_run_with_settlement_records_maker_fill_from_trade_event();
  return 0;
}
