#include "engines/polymarket/feed/feed.hpp"

#include "engines/polymarket/engine/accountant.hpp"

#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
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
  const auto unique_name =
      std::string(prefix) + "-" +
      std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()) +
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

KaroBTCoreData::MarketEvent make_event(std::string_view market_id,
                                       std::string_view asset_id,
                                       std::uint64_t exch_ts, double px,
                                       double qty, std::uint16_t ev,
                                       std::int8_t side, std::int8_t token_id) {
  return KaroBTCoreData::MarketEvent{
      .instrument_id = make_instrument_id(market_id, asset_id),
      .exch_ts = exch_ts,
      .local_ts = exch_ts + 100U,
      .order_id = 0U,
      .ival = 0U,
      .px = px,
      .qty = qty,
      .fval = 0.0,
      .ev = ev,
      .side = side,
      .token_id = token_id,
  };
}

void test_event_artifact_round_trip_preserves_header_and_events() {
  TempPathGuard artifact_path{.path = make_temp_path("feed-events")};
  const std::vector<KaroBTCoreData::MarketEvent> events{
      make_event("condition-1", "token-up", 1000U, 0.45, 3.0,
                 KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::BUY_EVENT, BID,
                 UP_TOKEN),
      make_event("condition-1", "token-down", 1000U, 0.55, 4.0,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::SELL_EVENT,
                 ASK, DOWN_TOKEN),
  };

  feed::write_event_artifact(artifact_path.path, std::span(events));
  const auto artifact = feed::open_event_artifact(artifact_path.path);

  assert(artifact.header().version == feed::EVENT_ARTIFACT_VERSION);
  assert(artifact.header().event_count == events.size());
  assert(artifact.events().size() == events.size());
  assert(artifact.events()[0].side == BID);
  assert(artifact.events()[0].token_id == UP_TOKEN);
  assert(artifact.events()[1].side == ASK);
  assert(artifact.events()[1].token_id == DOWN_TOKEN);

  std::cout << "test_event_artifact_round_trip_preserves_header_and_events PASS"
            << '\n';
}

void test_depth_artifact_round_trip_preserves_header_refs_and_levels() {
  TempPathGuard artifact_path{.path = make_temp_path("feed-depth")};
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
          .token_id = DOWN_TOKEN,
          .side = ASK,
          .reserved = 0U,
          .levels_offset = 2U,
          .levels_count = 1U,
          .flags = 0U,
      },
  };
  const std::vector<feed::WiredLevel> levels{
      {.price = 0.45f, .size = 3.0f}, // BID count from 0 -> 2
      {.price = 0.44f, .size = 1.0f},
      {.price = 0.56f, .size = 2.0f}, // ASK count from 2
  };

  feed::write_depth_artifact(artifact_path.path, std::span(snapshot_refs),
                             std::span(levels));
  const auto artifact = feed::open_depth_artifact(artifact_path.path);

  assert(artifact.header().version == feed::DEPTH_ARTIFACT_VERSION);
  assert(artifact.header().snapshot_ref_count == snapshot_refs.size());
  assert(artifact.header().level_count == levels.size());
  assert(artifact.snapshot_refs().size() == snapshot_refs.size());
  assert(artifact.levels().size() == levels.size());

  const auto up_levels = artifact.levels_at(0U);
  assert(up_levels.size() == 2U);
  assert(up_levels[0].price == 0.45f);
  assert(up_levels[1].price == 0.44f);

  const auto down_levels = artifact.levels_at(1U);
  assert(down_levels.size() == 1U);
  assert(down_levels[0].price == 0.56f);

  std::cout
      << "test_depth_artifact_round_trip_preserves_header_refs_and_levels PASS"
      << '\n';
}

void test_empty_artifacts_are_readable() {
  TempPathGuard events_path{.path = make_temp_path("feed-empty-events")};
  TempPathGuard depth_path{.path = make_temp_path("feed-empty-depth")};
  const std::vector<KaroBTCoreData::MarketEvent> no_events;
  const std::vector<feed::DepthSnapshotRef> no_snapshot_refs;
  const std::vector<feed::WiredLevel> no_levels;

  feed::write_event_artifact(events_path.path, std::span(no_events));
  feed::write_depth_artifact(depth_path.path, std::span(no_snapshot_refs),
                             std::span(no_levels));

  const auto events_artifact = feed::open_event_artifact(events_path.path);
  const auto depth_artifact = feed::open_depth_artifact(depth_path.path);

  assert(events_artifact.header().event_count == 0U);
  assert(events_artifact.events().empty());
  assert(depth_artifact.header().snapshot_ref_count == 0U);
  assert(depth_artifact.header().level_count == 0U);
  assert(depth_artifact.snapshot_refs().empty());
  assert(depth_artifact.levels().empty());

  std::cout << "test_empty_artifacts_are_readable PASS" << '\n';
}

feed::FeedArtifacts make_feed_artifacts(std::uint64_t base_ts) {
  feed::FeedArtifacts artifacts;
  artifacts.events.push_back(
      make_event("condition-1", "token-up", base_ts, 0.45, 2.0,
                 KaroBTCoreData::SNAPSHOT_EVENT | KaroBTCoreData::BUY_EVENT,
                 BID, UP_TOKEN));
  artifacts.snapshot_refs.push_back(feed::DepthSnapshotRef{
      .exch_ts = base_ts,
      .token_id = UP_TOKEN,
      .side = BID,
      .reserved = 0U,
      .levels_offset = 0U,
      .levels_count = 1U,
      .flags = 0U,
  });
  artifacts.levels.push_back(feed::WiredLevel{.price = 0.45f, .size = 2.0f});
  return artifacts;
}

void clobber_event_artifact_version(const std::filesystem::path &path,
                                    std::uint32_t version) {
  std::fstream out(path, std::ios::binary | std::ios::in | std::ios::out);
  assert(out.is_open());
  out.write(reinterpret_cast<const char *>(&version),
            static_cast<std::streamsize>(sizeof(version)));
  assert(out.good());
}

void test_backtest_feed_cache_miss_and_hit() {
  TempPathGuard cache_root{.path = make_temp_path("feed-cache")};
  int build_calls = 0;

  feed::BacktestFeed feed(cache_root.path, [&](const feed::FeedRequest &) {
    ++build_calls;
    return make_feed_artifacts(1000U);
  });
  const feed::FeedRequest request{
      .slug = "btc-updown-15m",
      .epoch_range = {.start_seconds = 100U, .end_seconds = 200U},
      .api_key = std::nullopt,
      .interval_secs = 60U,
  };

  const auto first_session = feed.open(request);
  const auto cache_paths = feed::resolve_cache_paths(cache_root.path, request);
  assert(build_calls == 1);
  assert(std::filesystem::exists(cache_paths.events_path));
  assert(std::filesystem::exists(cache_paths.depth_path));
  assert(first_session.events().size() == 1U);

  const auto second_session = feed.open(request);
  assert(build_calls == 1);
  assert(second_session.events().size() == 1U);
}

void test_backtest_feed_rebuilds_on_version_mismatch() {
  TempPathGuard cache_root{.path = make_temp_path("feed-version")};
  int build_calls = 0;

  feed::BacktestFeed feed(cache_root.path, [&](const feed::FeedRequest &) {
    ++build_calls;
    return make_feed_artifacts(1000U * static_cast<std::uint64_t>(build_calls));
  });
  const feed::FeedRequest request{
      .slug = "btc-updown-15m",
      .epoch_range = {.start_seconds = 100U, .end_seconds = 200U},
      .api_key = std::nullopt,
      .interval_secs = 60U,
  };

  (void)feed.open(request);
  assert(build_calls == 1);

  const auto cache_paths = feed::resolve_cache_paths(cache_root.path, request);
  clobber_event_artifact_version(cache_paths.events_path, 999U);

  const auto rebuilt_session = feed.open(request);
  assert(build_calls == 2);
  assert(rebuilt_session.events()[0].exch_ts == 2000U);
}

void test_backtest_feed_rebuilds_partial_cache() {
  TempPathGuard cache_root{.path = make_temp_path("feed-partial")};
  int build_calls = 0;

  feed::BacktestFeed feed(cache_root.path, [&](const feed::FeedRequest &) {
    ++build_calls;
    return make_feed_artifacts(1000U * static_cast<std::uint64_t>(build_calls));
  });
  const feed::FeedRequest request{
      .slug = "btc-updown-15m",
      .epoch_range = {.start_seconds = 100U, .end_seconds = 200U},
      .api_key = std::nullopt,
      .interval_secs = 60U,
  };

  (void)feed.open(request);
  assert(build_calls == 1);

  const auto cache_paths = feed::resolve_cache_paths(cache_root.path, request);
  std::filesystem::remove(cache_paths.depth_path);

  const auto rebuilt_session = feed.open(request);
  assert(build_calls == 2);
  assert(rebuilt_session.events()[0].exch_ts == 2000U);
}

} // namespace

int main() {
  test_event_artifact_round_trip_preserves_header_and_events();
  test_depth_artifact_round_trip_preserves_header_refs_and_levels();
  test_empty_artifacts_are_readable();
  test_backtest_feed_cache_miss_and_hit();
  test_backtest_feed_rebuilds_on_version_mismatch();
  test_backtest_feed_rebuilds_partial_cache();
  return 0;
}
