#include "engines/polymarket/data/loader.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <span>
#include <string>
#include <string_view>

bool equals_cstr(const char (&buffer)[256], std::string_view expected) {
  return std::string_view(buffer) == expected;
}

KaroBTCoreData::InstrumentId make_instrument_id(std::string_view market_id,
                                                std::string_view asset_id) {
  KaroBTCoreData::InstrumentId instrument_id{};
  std::strncpy(instrument_id.market_id, market_id.data(),
               sizeof(instrument_id.market_id) - 1);
  std::strncpy(instrument_id.asset_id, asset_id.data(),
               sizeof(instrument_id.asset_id) - 1);
  return instrument_id;
}

KaroBTCoreData::MarketEvent make_event(std::string_view market_id,
                                       std::string_view asset_id,
                                       uint64_t local_ts,
                                       uint16_t ev,
                                       uint64_t ival) {
  return KaroBTCoreData::MarketEvent{
      .instrument_id = make_instrument_id(market_id, asset_id),
      .exch_ts = local_ts,
      .local_ts = local_ts,
      .order_id = 0,
      .ival = ival,
      .px = 0.0,
      .qty = 0.0,
      .fval = 0.0,
      .ev = ev,
  };
}

const KaroBTCoreData::MarketEvent *
find_event(const std::vector<KaroBTCoreData::MarketEvent> &events,
           std::string_view asset_id, double px) {
  constexpr double tolerance = 1e-6;
  for (const auto &event : events) {
    if (equals_cstr(event.instrument_id.asset_id, asset_id) &&
        std::abs(event.px - px) < tolerance) {
      return &event;
    }
  }

  return nullptr;
}

void test_build_market_snapshots_url() {
  cpr::Session session;
  const auto start = std::chrono::system_clock::from_time_t(0);
  const auto end = start + std::chrono::minutes(15);

  const auto url = build_market_snapshots_url(session, "market-123", "BTC",
                                              start, end, 100U, 0U);

  assert(url.find("/markets/market-123/snapshots") != std::string::npos);
  assert(url.find("include_orderbook=true") != std::string::npos);
  assert(url.find("coin=BTC") != std::string::npos);
}

void test_coin_from_slug() {
  assert(get_coin_from_slug("btc-updown-15m") == "BTC");
  assert(get_coin_from_slug("eth-updown-1h") == "ETH");
}

void test_extract_market_ids() {
  const auto body = R"({"id":"event-1","markets":[{"id":"m1","conditionId":"c1"},{"id":"m2","conditionId":"c2"}]})";
  const auto ids = extract_market_ids(body);

  assert(ids.size() == 2);
  assert(ids[0] == "m1");
  assert(ids[1] == "m2");
}

void test_format_snapshot_summary() {
  PolyBacktestApiSchemas::SnapshotInner snapshot{
      1, "2026-01-01T00:00:00Z", "m1", 100000.0f, 0.55f, 0.45f, {}, {}};

  const auto line = format_snapshot_summary(snapshot);

  assert(line.find("market=m1") != std::string::npos);
  assert(line.find("price_up=0.55") != std::string::npos);
}

void test_resolve_epoch_range_preserves_explicit_values() {
  const auto range = resolve_epoch_range(100U, 200U);

  assert(range.start_seconds == 100U);
  assert(range.end_seconds == 200U);
}

void test_resolve_epoch_range_backfills_start_from_end() {
  const uint64_t end_seconds = 3'000'000U;
  const uint64_t expected_start_seconds =
      end_seconds -
      std::chrono::duration_cast<std::chrono::seconds>(
          HistoricalScale::RETENTIAL_DURATION_DAYS)
          .count();

  const auto range = resolve_epoch_range(std::nullopt, end_seconds);

  assert(range.start_seconds == expected_start_seconds);
  assert(range.end_seconds == end_seconds);
}

void test_resolve_epoch_range_clamps_underflow_to_zero() {
  const uint64_t end_seconds = 10U;

  const auto range = resolve_epoch_range(std::nullopt, end_seconds);

  assert(range.start_seconds == 0U);
  assert(range.end_seconds == end_seconds);
}

void test_to_epoch_seconds_parses_iso8601_utc() {
  const auto epoch_seconds = to_epoch_seconds("2026-03-20T12:00:00Z");

  assert(epoch_seconds == 1'774'008'000U);
}

void test_to_epoch_seconds_rejects_non_utc_or_missing_z() {
  bool rejected_missing_z = false;
  bool rejected_offset = false;

  try {
    (void)to_epoch_seconds("2026-03-20T12:00:00");
  } catch (const std::runtime_error &) {
    rejected_missing_z = true;
  }

  try {
    (void)to_epoch_seconds("2026-03-20T12:00:00+07:00");
  } catch (const std::runtime_error &) {
    rejected_offset = true;
  }

  assert(rejected_missing_z);
  assert(rejected_offset);
}

void test_to_epoch_seconds_rejects_invalid_utc_calendar_values() {
  bool rejected_invalid_calendar = false;

  try {
    (void)to_epoch_seconds("2026-02-29T12:00:00Z");
  } catch (const std::runtime_error &) {
    rejected_invalid_calendar = true;
  }

  assert(rejected_invalid_calendar);
}

void test_split_epoch_range_into_windows_keeps_exact_window_in_one_window() {
  const EpochRange epoch_range{
      .start_seconds = 10U,
      .end_seconds = 10U + 7U * 24U * 60U * 60U,
  };

  const auto windows =
      split_epoch_range_into_windows(epoch_range, 7U * 24U * 60U * 60U);

  assert(windows.size() == 1);
  assert(windows[0].start_seconds == epoch_range.start_seconds);
  assert(windows[0].end_seconds == epoch_range.end_seconds);
  assert(windows[0].end_seconds - windows[0].start_seconds ==
         7U * 24U * 60U * 60U);
}

void test_split_epoch_range_into_windows_splits_multiple_contiguous_windows() {
  const EpochRange epoch_range{
      .start_seconds = 0U,
      .end_seconds = 14U * 24U * 60U * 60U,
  };

  const auto windows =
      split_epoch_range_into_windows(epoch_range, 7U * 24U * 60U * 60U);

  assert(windows.size() == 2);
  assert(windows[0].start_seconds == 0U);
  assert(windows[0].end_seconds == 7U * 24U * 60U * 60U);
  assert(windows[1].start_seconds == 7U * 24U * 60U * 60U);
  assert(windows[1].end_seconds == 14U * 24U * 60U * 60U);
  assert(windows[0].end_seconds == windows[1].start_seconds);
}

void test_get_start_epochs_of_interval_returns_canonical_rounded_epochs() {
  const auto start_epochs = get_start_epochs_of_interval(1'000U, 2'800U, 900U);

  assert(start_epochs == std::vector<uint64_t>({900U, 1'800U, 2'700U}));
}

void test_get_start_epochs_of_interval_returns_empty_for_empty_or_inverted_range() {
  assert(get_start_epochs_of_interval(1'000U, 1'000U, 900U).empty());
  assert(get_start_epochs_of_interval(1'200U, 1'100U, 900U).empty());
}

void test_plan_worker_fetches_partitions_start_epochs_without_overlap() {
  const std::vector<uint64_t> start_epochs{100U, 200U, 300U, 400U, 500U, 600U};

  const auto plans =
      plan_worker_fetches("btc-updown-15m", start_epochs,
                          EpochRange{.start_seconds = 100U, .end_seconds = 700U},
                          3U, 100U, std::filesystem::path("/tmp/test-data"));

  assert(plans.size() == 3);
  assert(plans[0].start_epochs == std::vector<uint64_t>({100U, 200U}));
  assert(plans[1].start_epochs == std::vector<uint64_t>({300U, 400U}));
  assert(plans[2].start_epochs == std::vector<uint64_t>({500U, 600U}));
  assert(plans[0].epoch_range.start_seconds == 100U);
  assert(plans[0].epoch_range.end_seconds == 300U);
  assert(plans[1].epoch_range.start_seconds == 300U);
  assert(plans[1].epoch_range.end_seconds == 500U);
  assert(plans[2].epoch_range.start_seconds == 500U);
  assert(plans[2].epoch_range.end_seconds == 700U);
  assert(plans[0].fetch_range.start_seconds == 100U);
  assert(plans[0].fetch_range.end_seconds == 300U);
  assert(plans[1].fetch_range.start_seconds == 300U);
  assert(plans[1].fetch_range.end_seconds == 500U);
  assert(plans[2].fetch_range.start_seconds == 500U);
  assert(plans[2].fetch_range.end_seconds == 700U);
}

void test_plan_worker_fetches_preserves_epoch_order_when_counts_are_uneven() {
  const std::vector<uint64_t> start_epochs{10U, 20U, 30U, 40U, 50U};

  const auto plans =
      plan_worker_fetches("btc-updown-15m", start_epochs,
                          EpochRange{.start_seconds = 10U, .end_seconds = 60U},
                          3U, 10U, std::filesystem::path("/tmp/test-data"));

  assert(plans.size() == 3);
  assert(plans[0].start_epochs == std::vector<uint64_t>({10U, 20U}));
  assert(plans[1].start_epochs == std::vector<uint64_t>({30U, 40U}));
  assert(plans[2].start_epochs == std::vector<uint64_t>({50U}));
  assert(plans[2].epoch_range.start_seconds == 50U);
  assert(plans[2].epoch_range.end_seconds == 60U);
  assert(plans[2].fetch_range.start_seconds == 50U);
  assert(plans[2].fetch_range.end_seconds == 60U);
}

void test_plan_worker_fetches_builds_output_paths_from_epoch_slices() {
  const std::vector<uint64_t> start_epochs{1U, 3U, 5U, 7U};

  const auto plans =
      plan_worker_fetches("btc-updown-15m", start_epochs,
                          EpochRange{.start_seconds = 1U, .end_seconds = 9U},
                          2U, 2U, std::filesystem::path("/tmp/test-data"));

  assert(plans.size() == 2);
  assert(plans[0].output_path ==
         std::filesystem::path("/tmp/test-data/btc-updown-15m-1-5"));
  assert(plans[1].output_path ==
         std::filesystem::path("/tmp/test-data/btc-updown-15m-5-9"));
}

void test_plan_worker_fetches_returns_no_plans_for_empty_epochs() {
  const auto plans =
      plan_worker_fetches("btc-updown-15m", std::vector<uint64_t>{},
                          EpochRange{.start_seconds = 0U, .end_seconds = 60U},
                          4U, 60U,
                          std::filesystem::path("/tmp/test-data"));

  assert(plans.empty());
}

void test_plan_worker_fetches_clips_fetch_range_to_requested_window_edges() {
  const std::vector<uint64_t> start_epochs{900U, 1800U, 2700U};

  const auto plans =
      plan_worker_fetches("btc-updown-15m", start_epochs,
                          EpochRange{.start_seconds = 1000U,
                                     .end_seconds = 2800U},
                          2U, 900U, std::filesystem::path("/tmp/test-data"));

  assert(plans.size() == 2);
  assert(plans[0].epoch_range.start_seconds == 900U);
  assert(plans[0].epoch_range.end_seconds == 2700U);
  assert(plans[0].fetch_range.start_seconds == 1000U);
  assert(plans[0].fetch_range.end_seconds == 2700U);
  assert(plans[0].output_path ==
         std::filesystem::path("/tmp/test-data/btc-updown-15m-1000-2700"));
  assert(plans[1].epoch_range.start_seconds == 2700U);
  assert(plans[1].epoch_range.end_seconds == 3600U);
  assert(plans[1].fetch_range.start_seconds == 2700U);
  assert(plans[1].fetch_range.end_seconds == 2800U);
  assert(plans[1].output_path ==
         std::filesystem::path("/tmp/test-data/btc-updown-15m-2700-2800"));
}

void test_filter_trades_by_epoch_range_keeps_only_half_open_window() {
  const std::vector<PolymarketApiSchemas::Trade> trades{
      {
          .proxyWallet = "wallet-1",
          .side = "buy",
          .asset = "token-up",
          .conditionId = "condition-1",
          .size = 2.0f,
          .price = 0.46f,
          .timestamp = 999'999U,
          .name = "trade-before",
          .transactionHash = "tx-before",
      },
      {
          .proxyWallet = "wallet-2",
          .side = "buy",
          .asset = "token-up",
          .conditionId = "condition-1",
          .size = 3.0f,
          .price = 0.47f,
          .timestamp = 1'000'000U,
          .name = "trade-at-start",
          .transactionHash = "tx-start",
      },
      {
          .proxyWallet = "wallet-3",
          .side = "sell",
          .asset = "token-down",
          .conditionId = "condition-1",
          .size = 4.0f,
          .price = 0.48f,
          .timestamp = 2'799'999U,
          .name = "trade-inside",
          .transactionHash = "tx-inside",
      },
      {
          .proxyWallet = "wallet-4",
          .side = "sell",
          .asset = "token-down",
          .conditionId = "condition-1",
          .size = 5.0f,
          .price = 0.49f,
          .timestamp = 2'800'000U,
          .name = "trade-at-end",
          .transactionHash = "tx-end",
      },
  };

  const auto filtered_trades = filter_trades_by_epoch_range(
      std::span<const PolymarketApiSchemas::Trade>{trades},
      EpochRange{.start_seconds = 1000U, .end_seconds = 2800U});

  assert(filtered_trades.size() == 2);
  assert(filtered_trades[0].name == "trade-at-start");
  assert(filtered_trades[1].name == "trade-inside");
}

void test_copy_market_event_preserves_identity_and_timestamps() {
  KaroBTCoreData::MarketEvent source = make_event(
      "condition-3", "token-up-3", 1234U, KaroBTCoreData::TRADE_EVENT, 9U);
  source.local_ts = 5678U;
  source.order_id = 42U;
  source.px = 0.61;
  source.qty = 7.0;
  source.fval = 1.5;

  KaroBTCoreData::MarketEvent destination{};
  copy_market_event(destination, source);

  assert(equals_cstr(destination.instrument_id.market_id, "condition-3"));
  assert(equals_cstr(destination.instrument_id.asset_id, "token-up-3"));
  assert(destination.exch_ts == 1234U);
  assert(destination.local_ts == 5678U);
  assert(destination.order_id == 42U);
  assert(destination.ival == 9U);
  assert(std::abs(destination.px - 0.61) < 1e-6);
  assert(std::abs(destination.qty - 7.0) < 1e-6);
  assert(std::abs(destination.fval - 1.5) < 1e-6);
  assert(destination.ev == KaroBTCoreData::TRADE_EVENT);
}

void test_format_market_event_line_prints_all_fields() {
  const auto event = make_event("condition-1", "token-up-1", 1234U,
                                KaroBTCoreData::TRADE_EVENT, 42U);

  const auto line = format_market_event_line(event);

  assert(line.find('\0') == std::string::npos);
  assert(line.find("market_id=condition-1") != std::string::npos);
  assert(line.find("asset_id=token-up-1") != std::string::npos);
  assert(line.find("exch_ts=1234") != std::string::npos);
  assert(line.find("local_ts=1234") != std::string::npos);
  assert(line.find("order_id=0") != std::string::npos);
  assert(line.find("ival=42") != std::string::npos);
  assert(line.find("ev=") != std::string::npos);
}

void test_market_event_to_json_returns_expected_fields() {
  const auto event = make_event("condition-2", "token-down-2", 9876U,
                                KaroBTCoreData::SNAPSHOT_EVENT, 7U);

  const auto json_event = market_event_to_json(event);

  assert(json_event.at("market_id") == "condition-2");
  assert(json_event.at("asset_id") == "token-down-2");
  assert(json_event.at("exch_ts") == 9876U);
  assert(json_event.at("local_ts") == 9876U);
  assert(json_event.at("order_id") == 0U);
  assert(json_event.at("ival") == 7U);
  assert(json_event.at("ev") == KaroBTCoreData::SNAPSHOT_EVENT);
}

void test_build_market_event_bucket_view_path_writes_under_data_views() {
  const auto view_path = build_market_event_bucket_view_path(
      std::filesystem::path("data/btc-updown-15m-1000-2000"), false,
      std::filesystem::path("/tmp/project-root"));

  assert(view_path ==
         std::filesystem::path(
             "/tmp/project-root/data/views/btc-updown-15m-1000-2000.txt"));
}

void test_build_market_event_bucket_view_path_uses_json_extension() {
  const auto view_path = build_market_event_bucket_view_path(
      std::filesystem::path("data/btc-updown-15m-1000-2000.bin"), true,
      std::filesystem::path("/tmp/project-root"));

  assert(view_path ==
         std::filesystem::path(
             "/tmp/project-root/data/views/btc-updown-15m-1000-2000.json"));
}

void test_render_market_event_bucket_text_formats_header_and_events() {
  const auto event = make_event("condition-1", "token-up-1", 1234U,
                                KaroBTCoreData::TRADE_EVENT, 42U);
  const std::vector<KaroBTCoreData::MarketEvent> events{event};

  const auto output =
      render_market_event_bucket_text(1000U, 2000U, std::span{events});

  assert(output.find("start_time_ms=1000\n") != std::string::npos);
  assert(output.find("end_time_ms=2000\n") != std::string::npos);
  assert(output.find("events_written=1\n") != std::string::npos);
  assert(output.find("[0] market_id=condition-1") != std::string::npos);
}

void test_merge_windowed_market_events_preserves_global_ordering() {
  const auto first_trade =
      make_event("condition-1", "token-up-1", 1000U,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::BUY_EVENT, 0U);
  const auto first_snapshot =
      make_event("condition-1", "token-up-1", 1000U,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::BUY_EVENT,
                 1U);
  const auto second_trade =
      make_event("condition-2", "token-down-2", 900U,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::SELL_EVENT, 0U);
  const auto second_snapshot =
      make_event("condition-2", "token-down-2", 900U,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::SELL_EVENT,
                 1U);

  const std::vector<std::vector<KaroBTCoreData::MarketEvent>> windowed_events{
      {first_snapshot, first_trade},
      {second_snapshot, second_trade},
  };

  const auto merged_events = merge_windowed_market_events(windowed_events);

  assert(merged_events.size() == 4);
  assert(merged_events[0].local_ts == 900U);
  assert((merged_events[0].ev & KaroBTCoreData::TRADE_EVENT) != 0);
  assert(merged_events[0].ival == 0U);

  assert(merged_events[1].local_ts == 900U);
  assert((merged_events[1].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert(merged_events[1].ival == 1U);

  assert(merged_events[2].local_ts == 1000U);
  assert((merged_events[2].ev & KaroBTCoreData::TRADE_EVENT) != 0);
  assert(merged_events[2].ival == 0U);

  assert(merged_events[3].local_ts == 1000U);
  assert((merged_events[3].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert(merged_events[3].ival == 1U);
}

void test_merge_windowed_market_events_uses_source_sequence_for_trade_ties() {
  auto earlier_trade =
      make_event("condition-1", "token-up-1", 1000U,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::BUY_EVENT, 0U);
  auto later_trade =
      make_event("condition-2", "token-down-2", 1000U,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::SELL_EVENT, 1U);

  earlier_trade.local_ts = 1100U;
  later_trade.local_ts = 1100U;

  const std::vector<std::vector<KaroBTCoreData::MarketEvent>> windowed_events{
      {later_trade},
      {earlier_trade},
  };

  const auto merged_events = merge_windowed_market_events(windowed_events);

  assert(merged_events.size() == 2);
  assert(equals_cstr(merged_events[0].instrument_id.market_id, "condition-1"));
  assert(merged_events[0].ival == 0U);
  assert(equals_cstr(merged_events[1].instrument_id.market_id, "condition-2"));
  assert(merged_events[1].ival == 1U);
}

void test_parse_snapshots_response_with_nullable_snapshot_metadata() {
  const auto body = R"({
    "market": {
      "market_id": "market-1",
      "event_id": "event-1",
      "slug": "btc-updown-15m",
      "condition_id": "condition-1",
      "market_type": "binary",
      "start_time": "2026-01-01T00:00:00Z",
      "end_time": "2026-01-01T00:15:00Z",
      "clob_token_up": "token-up",
      "clob_token_down": "token-down",
      "resolved_at": "",
      "created_at": "",
      "updated_at": ""
    },
    "snapshots": [{
      "id": 1,
      "time": "2026-01-01 00:00:00",
      "market_id": "market-1",
      "btc_price": null,
      "price_up": null,
      "price_down": null,
      "orderbook_up": {"bids": [], "asks": []},
      "orderbook_down": {"bids": [], "asks": []}
    }],
    "total": 1,
    "limit": 1,
    "offset": 0
  })";

  const auto parsed = nlohmann::json::parse(body)
                          .get<PolyBacktestApiSchemas::SnapshotsResponse>();

  assert(parsed.snapshots.size() == 1);
  assert(std::isnan(parsed.snapshots[0].btc_price));
  assert(std::isnan(parsed.snapshots[0].price_up));
  assert(std::isnan(parsed.snapshots[0].price_down));
}

void test_parse_polymarket_binary_orderbooks_depth() {
  PolyBacktestApiSchemas::SnapshotsResponse snapshots{
      .market =
          {
              .market_id = "market-1",
              .event_id = "event-1",
              .slug = "btc-updown-15m",
              .condition_id = "condition-1",
              .market_type = "binary",
              .start_time = "2026-01-01T00:00:00Z",
              .end_time = "2026-01-01T00:15:00Z",
              .clob_token_up = "token-up",
              .clob_token_down = "token-down",
              .resolved_at = "",
              .created_at = "",
              .updated_at = "",
          },
      .snapshots =
          {{
               .id = 1,
               .time = "2026-01-01 00:00:00",
               .market_id = "market-1",
               .btc_price = 100000.0f,
               .price_up = 0.55f,
               .price_down = 0.45f,
               .orderbook_up =
                   {
                       .bids = {{.price = 0.45f, .size = 4.0f},
                                {.price = 0.44f, .size = 1.0f}},
                       .asks = {{.price = 0.56f, .size = 2.0f}},
                   },
               .orderbook_down =
                   {
                       .bids = {{.price = 0.30f, .size = 8.0f}},
                       .asks = {},
                   },
           },
           {
               .id = 2,
               .time = "2026-01-01 00:01:00",
               .market_id = "market-1",
               .btc_price = 100050.0f,
               .price_up = 0.57f,
               .price_down = 0.43f,
               .orderbook_up =
                   {
                       .bids = {{.price = 0.45f, .size = 5.0f},
                                {.price = 0.44f, .size = 1.0f}},
                       .asks = {},
                   },
               .orderbook_down =
                   {
                       .bids = {{.price = 0.30f, .size = 8.0f}},
                       .asks = {{.price = 0.35f, .size = 7.0f}},
                   },
           }},
      .total = 2,
      .limit = 2,
      .offset = 0,
  };

  const auto snapshot_ts =
      to_epoch_milliseconds(to_timepoint("2026-01-01 00:00:00"));
  const std::vector<PolymarketApiSchemas::Trade> trades{
      {
          .proxyWallet = "wallet-1",
          .side = "buy",
          .asset = "token-up",
          .conditionId = "condition-1",
          .size = 2.0f,
          .price = 0.46f,
          .timestamp = snapshot_ts,
          .name = "trade-1",
          .transactionHash = "tx-1",
      },
      {
          .proxyWallet = "wallet-2",
          .side = "sell",
          .asset = "token-down",
          .conditionId = "condition-1",
          .size = 3.0f,
          .price = 0.34f,
          .timestamp = snapshot_ts,
          .name = "trade-2",
          .transactionHash = "tx-2",
      },
  };

  const auto events = parse_polymarket_binary_orderbooks_depth(
      snapshots, std::span<const PolymarketApiSchemas::Trade>{trades});
  constexpr double tolerance = 1e-6;
  assert(events.size() == 8);

  assert(events[0].local_ts == snapshot_ts + 100);
  assert((events[0].ev & KaroBTCoreData::TRADE_EVENT) != 0);
  assert((events[0].ev & KaroBTCoreData::BUY_EVENT) != 0);
  assert(equals_cstr(events[0].instrument_id.asset_id, "token-up"));
  assert(events[0].side == BID);
  assert(events[0].token_id == UP_TOKEN);
  assert(std::abs(events[0].px - 0.46) < tolerance);
  assert(std::abs(events[0].qty - 2.0) < tolerance);
  assert(events[0].ival == 0);

  assert(events[1].local_ts == snapshot_ts + 100);
  assert((events[1].ev & KaroBTCoreData::TRADE_EVENT) != 0);
  assert((events[1].ev & KaroBTCoreData::SELL_EVENT) != 0);
  assert(equals_cstr(events[1].instrument_id.asset_id, "token-down"));
  assert(events[1].side == ASK);
  assert(events[1].token_id == DOWN_TOKEN);
  assert(std::abs(events[1].px - 0.34) < tolerance);
  assert(std::abs(events[1].qty - 3.0) < tolerance);
  assert(events[1].ival == 1);

  assert((events[2].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert((events[2].ev & DEPTH_SNAPSHOT) != 0);
  assert((events[2].ev & KaroBTCoreData::DEPTH_EVENT) != 0);
  assert((events[2].ev & KaroBTCoreData::BUY_EVENT) != 0);
  assert(equals_cstr(events[2].instrument_id.asset_id, "token-up"));
  assert(events[2].side == BID);
  assert(events[2].token_id == UP_TOKEN);
  assert(std::abs(events[2].px - 0.45) < tolerance);
  assert(std::abs(events[2].qty - 4.0) < tolerance);
  assert(events[2].ival == 2);

  assert((events[3].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert((events[3].ev & DEPTH_SNAPSHOT) != 0);
  assert((events[3].ev & KaroBTCoreData::SELL_EVENT) != 0);
  assert(equals_cstr(events[3].instrument_id.asset_id, "token-up"));
  assert(events[3].side == ASK);
  assert(events[3].token_id == UP_TOKEN);
  assert(std::abs(events[3].px - 0.56) < tolerance);
  assert(std::abs(events[3].qty - 2.0) < tolerance);
  assert(events[3].ival == 3);

  assert((events[4].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert((events[4].ev & DEPTH_SNAPSHOT) != 0);
  assert((events[4].ev & KaroBTCoreData::BUY_EVENT) != 0);
  assert(equals_cstr(events[4].instrument_id.asset_id, "token-down"));
  assert(events[4].side == BID);
  assert(events[4].token_id == DOWN_TOKEN);
  assert(std::abs(events[4].px - 0.30) < tolerance);
  assert(std::abs(events[4].qty - 8.0) < tolerance);
  assert(events[4].ival == 4);

  assert((events[5].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert((events[5].ev & DEPTH_SNAPSHOT) != 0);
  assert((events[5].ev & KaroBTCoreData::BUY_EVENT) != 0);
  assert(equals_cstr(events[5].instrument_id.asset_id, "token-up"));
  assert(events[5].side == BID);
  assert(events[5].token_id == UP_TOKEN);
  assert(events[5].local_ts > events[4].local_ts);
  assert(std::abs(events[5].px - 0.45) < tolerance);
  assert(std::abs(events[5].qty - 5.0) < tolerance);
  assert(events[5].ival == 5);

  assert((events[6].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert((events[6].ev & DEPTH_SNAPSHOT) != 0);
  assert((events[6].ev & KaroBTCoreData::BUY_EVENT) != 0);
  assert(equals_cstr(events[6].instrument_id.asset_id, "token-down"));
  assert(events[6].side == BID);
  assert(events[6].token_id == DOWN_TOKEN);
  assert(std::abs(events[6].px - 0.30) < tolerance);
  assert(std::abs(events[6].qty - 8.0) < tolerance);
  assert(events[6].ival == 6);

  assert((events[7].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert((events[7].ev & DEPTH_SNAPSHOT) != 0);
  assert((events[7].ev & KaroBTCoreData::SELL_EVENT) != 0);
  assert(equals_cstr(events[7].instrument_id.asset_id, "token-down"));
  assert(events[7].side == ASK);
  assert(events[7].token_id == DOWN_TOKEN);
  assert(std::abs(events[7].px - 0.35) < tolerance);
  assert(std::abs(events[7].qty - 7.0) < tolerance);
  assert(events[7].ival == 7);
}

void test_parse_polymarket_binary_orderbooks_depth_skips_empty_and_zero_levels() {
  PolyBacktestApiSchemas::SnapshotsResponse snapshots{
      .market =
          {
              .market_id = "market-1",
              .event_id = "event-1",
              .slug = "btc-updown-15m",
              .condition_id = "condition-1",
              .market_type = "binary",
              .start_time = "2026-01-01T00:00:00Z",
              .end_time = "2026-01-01T00:15:00Z",
              .clob_token_up = "token-up",
              .clob_token_down = "token-down",
              .resolved_at = "",
              .created_at = "",
              .updated_at = "",
          },
      .snapshots =
          {{
               .id = 1,
               .time = "2026-01-01 00:00:00",
               .market_id = "market-1",
               .btc_price = 100000.0f,
               .price_up = 0.55f,
               .price_down = 0.45f,
               .orderbook_up = {.bids = {{.price = 0.45f, .size = 0.0f}},
                                .asks = {{.price = 0.56f, .size = 2.0f}}},
               .orderbook_down = {.bids = {}, .asks = {{.price = 0.35f, .size = 0.0f}}},
           },
           {
               .id = 2,
               .time = "2026-01-01 00:01:00",
               .market_id = "market-1",
               .btc_price = 100050.0f,
               .price_up = 0.57f,
               .price_down = 0.43f,
               .orderbook_up = {.bids = {}, .asks = {}},
               .orderbook_down = {.bids = {{.price = 0.33f, .size = 4.0f}}, .asks = {}},
           }},
      .total = 2,
      .limit = 2,
      .offset = 0,
  };

  const auto events = parse_polymarket_binary_orderbooks_depth(snapshots);

  constexpr double tolerance = 1e-6;
  assert(events.size() == 2);
  assert(equals_cstr(events[0].instrument_id.asset_id, "token-up"));
  assert((events[0].ev & KaroBTCoreData::SELL_EVENT) != 0);
  assert(std::abs(events[0].px - 0.56) < tolerance);
  assert(std::abs(events[0].qty - 2.0) < tolerance);
  assert(events[0].ival == 0);

  assert(equals_cstr(events[1].instrument_id.asset_id, "token-down"));
  assert((events[1].ev & KaroBTCoreData::BUY_EVENT) != 0);
  assert(std::abs(events[1].px - 0.33) < tolerance);
  assert(std::abs(events[1].qty - 4.0) < tolerance);
  assert(events[1].ival == 1);
}

void test_append_polymarket_binary_orderbook_depth_deltas() {
  const KaroBTCoreData::InstrumentId instrument_id{
      .market_id = "condition-1",
      .asset_id = "token-up",
  };
  const uint64_t exch_ts =
      to_epoch_milliseconds(to_timepoint("2026-01-01 00:01:00"));
  const uint16_t ev = KaroBTCoreData::DEPTH_EVENT |
                      KaroBTCoreData::EXCHANGE_EVENT |
                      KaroBTCoreData::BUY_EVENT;

  const std::vector<PolyBacktestApiSchemas::Level> prev_levels{
      {.price = 0.45f, .size = 4.0f},
      {.price = 0.44f, .size = 1.0f},
      {.price = 0.43f, .size = 2.0f},
  };
  const std::vector<PolyBacktestApiSchemas::Level> next_levels{
      {.price = 0.45f, .size = 5.0f},
      {.price = 0.44f, .size = 1.0f},
      {.price = 0.42f, .size = 7.0f},
  };

  std::vector<KaroBTCoreData::MarketEvent> events;
  append_polymarket_binary_orderbook_depth_deltas(
      events, prev_levels, next_levels, instrument_id, exch_ts, ev, UP_TOKEN);

  constexpr double tolerance = 1e-6;
  assert(events.size() == 3);

  const auto *changed_level = find_event(events, "token-up", 0.45);
  assert(changed_level != nullptr);
  assert(std::abs(changed_level->qty - 5.0) < tolerance);

  const auto *removed_level = find_event(events, "token-up", 0.43);
  assert(removed_level != nullptr);
  assert(std::abs(removed_level->qty) < tolerance);

  const auto *new_level = find_event(events, "token-up", 0.42);
  assert(new_level != nullptr);
  assert(std::abs(new_level->qty - 7.0) < tolerance);

  assert(find_event(events, "token-up", 0.44) == nullptr);
}

void test_pairwise_polymarket_binary_orderbooks_depth() {
  const PolyBacktestApiSchemas::Market market{
      .market_id = "market-1",
      .event_id = "event-1",
      .slug = "btc-updown-15m",
      .condition_id = "condition-1",
      .market_type = "binary",
      .start_time = "2026-01-01T00:00:00Z",
      .end_time = "2026-01-01T00:15:00Z",
      .clob_token_up = "token-up",
      .clob_token_down = "token-down",
      .resolved_at = "",
      .created_at = "",
      .updated_at = "",
  };

  const PolyBacktestApiSchemas::SnapshotInner prev_snapshot{
      .id = 1,
      .time = "2026-01-01 00:00:00",
      .market_id = "market-1",
      .btc_price = 100000.0f,
      .price_up = 0.55f,
      .price_down = 0.45f,
      .orderbook_up =
          {
              .bids = {{.price = 0.45f, .size = 4.0f},
                       {.price = 0.44f, .size = 1.0f}},
              .asks = {{.price = 0.56f, .size = 2.0f}},
          },
      .orderbook_down =
          {
              .bids = {{.price = 0.30f, .size = 8.0f}},
              .asks = {},
          },
  };

  const PolyBacktestApiSchemas::SnapshotInner next_snapshot{
      .id = 2,
      .time = "2026-01-01 00:01:00",
      .market_id = "market-1",
      .btc_price = 100050.0f,
      .price_up = 0.57f,
      .price_down = 0.43f,
      .orderbook_up =
          {
              .bids = {{.price = 0.45f, .size = 5.0f},
                       {.price = 0.44f, .size = 1.0f}},
              .asks = {},
          },
      .orderbook_down =
          {
              .bids = {{.price = 0.30f, .size = 8.0f}},
              .asks = {{.price = 0.35f, .size = 7.0f}},
          },
  };

  std::vector<KaroBTCoreData::MarketEvent> events;
  _process_polymarket_binary_orderbook_depth_pair_to_diff_delta(
      market, prev_snapshot, next_snapshot,
      [&events](const KaroBTCoreData::MarketEvent &event) {
        events.push_back(event);
      });

  constexpr double tolerance = 1e-6;
  assert(events.size() == 3);

  const auto *up_bid_update = find_event(events, "token-up", 0.45);
  assert(up_bid_update != nullptr);
  assert(std::abs(up_bid_update->qty - 5.0) < tolerance);

  const auto *removed_up_ask = find_event(events, "token-up", 0.56);
  assert(removed_up_ask != nullptr);
  assert(std::abs(removed_up_ask->qty) < tolerance);

  const auto *new_down_ask = find_event(events, "token-down", 0.35);
  assert(new_down_ask != nullptr);
  assert(std::abs(new_down_ask->qty - 7.0) < tolerance);

  assert(find_event(events, "token-up", 0.44) == nullptr);
  assert(find_event(events, "token-down", 0.30) == nullptr);
}

void test_build_polymarket_market_events_flattens_and_preserves_ordering() {
  const auto first_ts = to_epoch_milliseconds(to_timepoint("2026-01-01 00:00:00"));
  const auto second_ts =
      to_epoch_milliseconds(to_timepoint("2026-01-01 00:01:00"));

  const PolyBacktestApiSchemas::SnapshotsResponse condition_two_page{
      .market =
          {
              .market_id = "market-2",
              .event_id = "event-2",
              .slug = "btc-updown-15m",
              .condition_id = "condition-2",
              .market_type = "binary",
              .start_time = "2026-01-01T00:00:00Z",
              .end_time = "2026-01-01T00:15:00Z",
              .clob_token_up = "token-up-2",
              .clob_token_down = "token-down-2",
              .resolved_at = "",
              .created_at = "",
              .updated_at = "",
          },
      .snapshots =
          {{
              .id = 2,
              .time = "2026-01-01 00:01:00",
              .market_id = "market-2",
              .btc_price = 100100.0f,
              .price_up = 0.62f,
              .price_down = 0.38f,
              .orderbook_up =
                  {
                      .bids = {{.price = 0.50f, .size = 9.0f}},
                      .asks = {},
                  },
              .orderbook_down =
                  {
                      .bids = {},
                      .asks = {{.price = 0.40f, .size = 8.0f}},
                  },
          }},
      .total = 1,
      .limit = 1,
      .offset = 0,
  };

  const PolyBacktestApiSchemas::SnapshotsResponse condition_one_page{
      .market =
          {
              .market_id = "market-1",
              .event_id = "event-1",
              .slug = "btc-updown-15m",
              .condition_id = "condition-1",
              .market_type = "binary",
              .start_time = "2026-01-01T00:00:00Z",
              .end_time = "2026-01-01T00:15:00Z",
              .clob_token_up = "token-up-1",
              .clob_token_down = "token-down-1",
              .resolved_at = "",
              .created_at = "",
              .updated_at = "",
          },
      .snapshots =
          {{
              .id = 1,
              .time = "2026-01-01 00:00:00",
              .market_id = "market-1",
              .btc_price = 100000.0f,
              .price_up = 0.60f,
              .price_down = 0.40f,
              .orderbook_up =
                  {
                      .bids = {{.price = 0.45f, .size = 5.0f}},
                      .asks = {},
                  },
              .orderbook_down =
                  {
                      .bids = {},
                      .asks = {{.price = 0.55f, .size = 4.0f}},
                  },
          }},
      .total = 1,
      .limit = 1,
      .offset = 0,
  };

  const std::vector<PolyBacktestApiSchemas::SnapshotsResponse> snapshot_pages{
      condition_two_page,
      condition_one_page,
  };

  const std::unordered_map<std::string, std::vector<PolymarketApiSchemas::Trade>>
      trades_by_condition{
          {"condition-1",
           {{
               .proxyWallet = "wallet-1",
               .side = "buy",
               .asset = "token-up-1",
               .conditionId = "condition-1",
               .size = 2.0f,
               .price = 0.46f,
               .timestamp = first_ts,
               .name = "trade-1",
               .transactionHash = "tx-1",
           }}},
          {"condition-2",
           {{
               .proxyWallet = "wallet-2",
               .side = "sell",
               .asset = "token-down-2",
               .conditionId = "condition-2",
               .size = 3.0f,
               .price = 0.41f,
               .timestamp = second_ts,
               .name = "trade-2",
               .transactionHash = "tx-2",
           }}},
      };

  const auto events =
      build_polymarket_market_events(snapshot_pages, trades_by_condition);

  assert(events.size() == 6);

  for (std::size_t i = 1; i < events.size(); ++i) {
    assert(events[i - 1].local_ts <= events[i].local_ts);
  }

  assert((events[0].ev & KaroBTCoreData::TRADE_EVENT) != 0);
  assert(equals_cstr(events[0].instrument_id.market_id, "condition-1"));
  assert(equals_cstr(events[0].instrument_id.asset_id, "token-up-1"));
  assert(events[0].local_ts == first_ts + 100);

  assert((events[1].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert(equals_cstr(events[1].instrument_id.market_id, "condition-1"));
  assert(events[1].ival == 1);

  assert((events[2].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert(equals_cstr(events[2].instrument_id.market_id, "condition-1"));
  assert(events[2].ival == 2);

  assert((events[3].ev & KaroBTCoreData::TRADE_EVENT) != 0);
  assert(equals_cstr(events[3].instrument_id.market_id, "condition-2"));
  assert(equals_cstr(events[3].instrument_id.asset_id, "token-down-2"));
  assert(events[3].local_ts == second_ts + 100);

  assert((events[4].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert(equals_cstr(events[4].instrument_id.market_id, "condition-2"));
  assert(events[4].ival == 1);

  assert((events[5].ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0);
  assert(equals_cstr(events[5].instrument_id.market_id, "condition-2"));
  assert(events[5].ival == 2);
}

int main() {
  test_build_market_snapshots_url();
  test_coin_from_slug();
  test_extract_market_ids();
  test_format_snapshot_summary();
  test_resolve_epoch_range_preserves_explicit_values();
  test_resolve_epoch_range_backfills_start_from_end();
  test_resolve_epoch_range_clamps_underflow_to_zero();
  test_to_epoch_seconds_parses_iso8601_utc();
  test_to_epoch_seconds_rejects_non_utc_or_missing_z();
  test_to_epoch_seconds_rejects_invalid_utc_calendar_values();
  test_split_epoch_range_into_windows_keeps_exact_window_in_one_window();
  test_split_epoch_range_into_windows_splits_multiple_contiguous_windows();
  test_get_start_epochs_of_interval_returns_canonical_rounded_epochs();
  test_get_start_epochs_of_interval_returns_empty_for_empty_or_inverted_range();
  test_plan_worker_fetches_partitions_start_epochs_without_overlap();
  test_plan_worker_fetches_preserves_epoch_order_when_counts_are_uneven();
  test_plan_worker_fetches_builds_output_paths_from_epoch_slices();
  test_plan_worker_fetches_returns_no_plans_for_empty_epochs();
  test_plan_worker_fetches_clips_fetch_range_to_requested_window_edges();
  test_filter_trades_by_epoch_range_keeps_only_half_open_window();
  test_copy_market_event_preserves_identity_and_timestamps();
  test_format_market_event_line_prints_all_fields();
  test_market_event_to_json_returns_expected_fields();
  test_build_market_event_bucket_view_path_writes_under_data_views();
  test_build_market_event_bucket_view_path_uses_json_extension();
  test_render_market_event_bucket_text_formats_header_and_events();
  test_merge_windowed_market_events_preserves_global_ordering();
  test_merge_windowed_market_events_uses_source_sequence_for_trade_ties();
  test_parse_snapshots_response_with_nullable_snapshot_metadata();
  test_parse_polymarket_binary_orderbooks_depth();
  test_parse_polymarket_binary_orderbooks_depth_skips_empty_and_zero_levels();
  test_append_polymarket_binary_orderbook_depth_deltas();
  test_pairwise_polymarket_binary_orderbooks_depth();
  test_build_polymarket_market_events_flattens_and_preserves_ordering();
  return 0;
}
