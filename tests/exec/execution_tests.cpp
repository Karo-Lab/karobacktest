#include "engines/polymarket/exec/execution.hpp"

#include "engines/polymarket/feed/feed.hpp"

#include <cassert>
#include <chrono>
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

KaroBTCoreData::MarketEvent make_event(std::uint64_t exch_ts, std::uint16_t ev,
                                       std::int8_t side,
                                       std::int8_t token_id) {
  return KaroBTCoreData::MarketEvent{
      .instrument_id = make_instrument_id("condition-1", "token-up"),
      .exch_ts = exch_ts,
      .local_ts = exch_ts + 100U,
      .order_id = 0U,
      .ival = 0U,
      .px = 0.45,
      .qty = 1.0,
      .fval = 0.0,
      .ev = ev,
      .side = side,
      .token_id = token_id,
  };
}

class RecordingStrategy final : public IStrategy {
public:
  std::vector<std::uint64_t> seen_event_timestamps;

  void on_event(const std::vector<MarketEvent> &events,
                EngineTypes::MarketState &market_state,
                std::vector<Order> &out_orders) override {
    (void)market_state;
    (void)out_orders;
    for (const auto &event : events) {
      seen_event_timestamps.push_back(event.exch_ts);
    }
  }

  void on_fill(const EngineTypes::Fill &fill) override { (void)fill; }

  void on_order_update(const Order &order) override { (void)order; }
};

class EmittingStrategy final : public IStrategy {
public:
  std::vector<std::uint64_t> seen_event_timestamps;
  bool emitted_order = false;

  void on_event(const std::vector<MarketEvent> &events,
                EngineTypes::MarketState &market_state,
                std::vector<Order> &out_orders) override {
    (void)market_state;
    for (const auto &event : events) {
      seen_event_timestamps.push_back(event.exch_ts);
      if (!emitted_order) {
        out_orders.push_back(Order{
            .price = 0.60f,
            .qty_orig = 1.0f,
            .qty_leaves = 1.0f,
            .client_id = "order-1",
            .token_id = UP_TOKEN,
            .side = BID,
        });
        emitted_order = true;
      }
    }
  }

  void on_fill(const EngineTypes::Fill &fill) override { (void)fill; }

  void on_order_update(const Order &order) override { (void)order; }
};

void test_single_shot_strategy_emits_once_and_resets() {
  SingleShotStrategy strategy;
  EngineTypes::MarketState market_state{
      .slug = "btc-updown-15m",
      .ts = 1000U,
  };
  market_state.up_book.best_bid = 0.45f;
  market_state.up_book.best_bid_qty = 3.0f;
  market_state.up_book.best_ask = 0.55f;
  market_state.up_book.best_ask_qty = 2.0f;

  std::vector<Order> out_orders;
  const std::vector<MarketEvent> events{
      make_event(1000U,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::SELL_EVENT,
                 ASK, UP_TOKEN),
  };

  strategy.on_event(events, market_state, out_orders);
  assert(out_orders.size() == 1U);
  assert(out_orders.front().token_id == UP_TOKEN);
  assert(out_orders.front().side == BID);
  assert(out_orders.front().price == 0.55f);

  out_orders.clear();
  strategy.on_event(events, market_state, out_orders);
  assert(out_orders.empty());

  strategy.reset();
  strategy.on_event(events, market_state, out_orders);
  assert(out_orders.size() == 1U);
}

void test_execute_replays_feed_session_events_in_order() {
  std::vector<KaroBTCoreData::MarketEvent> events{
      make_event(1000U,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::BUY_EVENT, BID,
                 UP_TOKEN),
      make_event(2000U,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::BUY_EVENT,
                 BID, UP_TOKEN),
      make_event(3000U,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::SELL_EVENT, ASK,
                 DOWN_TOKEN),
  };
  TempPathGuard events_path{.path = make_temp_path("execution-events")};
  TempPathGuard depth_path{.path = make_temp_path("execution-depth")};
  feed::write_event_artifact(events_path.path, events);
  feed::write_depth_artifact(depth_path.path, {}, {});
  auto session =
      feed::BacktestFeedSession(feed::open_event_artifact(events_path.path),
                                feed::open_depth_artifact(depth_path.path));

  auto strategy = std::make_unique<RecordingStrategy>();
  auto *strategy_ptr = strategy.get();
  BacktestExecutor executor(ExecutorConfig{
                                .initial_capital = 1000.0f,
                                .taker_fee = 0.0f,
                                .maker_fee = 0.0f,
                                .maker_rebate = 0.0f,
                                .queue_model_type = QueueModelType::POWER3,
                            },
                            std::move(strategy));

  const auto result =
      executor.execute("btc-updown-15m", session, UP_TOKEN);

  assert((strategy_ptr->seen_event_timestamps ==
          std::vector<std::uint64_t>{1000U, 2000U, 3000U}));
  assert(result.slug == "btc-updown-15m");
}

void test_execute_runs_over_cached_feed_session() {
  TempPathGuard cache_root{.path = make_temp_path("execution-cache")};
  int build_calls = 0;

  feed::BacktestFeed feed(
      cache_root.path, [&](const feed::FeedRequest &) {
        ++build_calls;

        feed::FeedArtifacts artifacts;
        artifacts.events = {
            make_event(1500U,
                       KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::BUY_EVENT,
                       BID, UP_TOKEN),
            make_event(2500U,
                       KaroBTCoreData::TRADE_EVENT |
                           KaroBTCoreData::SELL_EVENT,
                       ASK, DOWN_TOKEN),
        };
        return artifacts;
      });
  const feed::FeedRequest request{
      .slug = "btc-updown-15m",
      .epoch_range = {.start_seconds = 100U, .end_seconds = 200U},
      .api_key = std::nullopt,
      .interval_secs = 60U,
  };
  auto session = feed.open(request);

  auto strategy = std::make_unique<RecordingStrategy>();
  auto *strategy_ptr = strategy.get();
  BacktestExecutor executor(ExecutorConfig{
                                .initial_capital = 1000.0f,
                                .taker_fee = 0.0f,
                                .maker_fee = 0.0f,
                                .maker_rebate = 0.0f,
                                .queue_model_type = QueueModelType::POWER3,
                            },
                            std::move(strategy));

  const auto result =
      executor.execute("btc-updown-15m", session, DOWN_TOKEN);

  assert(build_calls == 1);
  assert((strategy_ptr->seen_event_timestamps ==
          std::vector<std::uint64_t>{1500U, 2500U}));
  assert(result.slug == "btc-updown-15m");
  assert(result.outcome == "DOWN");
}

void test_execute_uses_emitted_orders_to_produce_backtest_results() {
  std::vector<KaroBTCoreData::MarketEvent> events{
      make_event(1000U,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::BUY_EVENT,
                 BID, UP_TOKEN),
      make_event(2000U,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::SELL_EVENT, ASK,
                 UP_TOKEN),
  };
  TempPathGuard events_path{.path = make_temp_path("execution-contract-events")};
  TempPathGuard depth_path{.path = make_temp_path("execution-contract-depth")};
  feed::write_event_artifact(events_path.path, events);
  feed::write_depth_artifact(depth_path.path, {}, {});
  auto session =
      feed::BacktestFeedSession(feed::open_event_artifact(events_path.path),
                                feed::open_depth_artifact(depth_path.path));

  auto strategy = std::make_unique<EmittingStrategy>();
  auto *strategy_ptr = strategy.get();
  BacktestExecutor executor(ExecutorConfig{
                                .initial_capital = 1000.0f,
                                .taker_fee = 0.0f,
                                .maker_fee = 0.0f,
                                .maker_rebate = 0.0f,
                                .queue_model_type = QueueModelType::POWER3,
                            },
                            std::move(strategy));

  const auto result =
      executor.execute("btc-updown-15m", session, UP_TOKEN);

  assert((strategy_ptr->seen_event_timestamps ==
          std::vector<std::uint64_t>{1000U, 2000U}));
  assert(strategy_ptr->emitted_order);
  assert(result.orders_submitted == 1U);
  assert(result.num_trades == 1U);
  assert(result.orders_filled == 1U);
  assert(result.start_ts == 1000U);
  assert(result.end_ts == 2000U);
  assert(result.duration_ts == 1000U);
}

void test_execute_runs_with_single_shot_strategy() {
  std::vector<KaroBTCoreData::MarketEvent> events{
      make_event(1000U,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::SELL_EVENT,
                 ASK, UP_TOKEN),
      make_event(2000U,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::BUY_EVENT,
                 BID, UP_TOKEN),
  };
  events[0].px = 0.50;
  events[0].qty = 2.0;
  events[1].px = 0.46;
  events[1].qty = 3.0;

  TempPathGuard events_path{.path = make_temp_path("execution-single-shot-events")};
  TempPathGuard depth_path{.path = make_temp_path("execution-single-shot-depth")};
  feed::write_event_artifact(events_path.path, events);
  feed::write_depth_artifact(depth_path.path, {}, {});
  auto session =
      feed::BacktestFeedSession(feed::open_event_artifact(events_path.path),
                                feed::open_depth_artifact(depth_path.path));

  BacktestExecutor executor(ExecutorConfig{
                                .initial_capital = 1000.0f,
                                .taker_fee = 0.0f,
                                .maker_fee = 0.0f,
                                .maker_rebate = 0.0f,
                                .queue_model_type = QueueModelType::POWER3,
                            },
                            std::make_unique<SingleShotStrategy>());

  const auto result =
      executor.execute("btc-updown-15m", session, UP_TOKEN);

  assert(result.slug == "btc-updown-15m");
  assert(result.orders_submitted == 1U);
  assert(result.num_trades == 1U);
  assert(result.num_buys == 1U);
  assert(result.outcome == "UP");
}

} // namespace

int main() {
  test_single_shot_strategy_emits_once_and_resets();
  test_execute_replays_feed_session_events_in_order();
  test_execute_runs_over_cached_feed_session();
  test_execute_uses_emitted_orders_to_produce_backtest_results();
  test_execute_runs_with_single_shot_strategy();
  return 0;
}
