#pragma once

#include "types/types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cpr/cpr.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace PolymarketApiSchemas {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(MarketItem, id, conditionId)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PolymarketResponse, id, markets)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Trade, proxyWallet, side, asset, conditionId,
                                   size, price, timestamp, name,
                                   transactionHash)
} // namespace PolymarketApiSchemas

namespace PolyBacktestApiSchemas {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Market, market_id, event_id, slug,
                                   condition_id, market_type, start_time,
                                   end_time, clob_token_up, clob_token_down,
                                   resolved_at, created_at, updated_at)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Level, price, size)
inline std::vector<Level> parse_levels_or_empty(const nlohmann::json &j,
                                                const char *key) {
  const auto it = j.find(key);
  if (it == j.end() || it->is_null()) {
    return {};
  }

  return it->get<std::vector<Level>>();
}

inline void from_json(const nlohmann::json &j, IOrderBook &orderbook) {
  orderbook.bids = parse_levels_or_empty(j, "bids");
  orderbook.asks = parse_levels_or_empty(j, "asks");
}
inline float parse_nullable_float_or_nan(const nlohmann::json &j,
                                         const char *key) {
  const auto it = j.find(key);
  if (it == j.end() || it->is_null()) {
    return std::numeric_limits<float>::quiet_NaN();
  }

  return it->get<float>();
}

inline void from_json(const nlohmann::json &j, SnapshotInner &snapshot) {
  j.at("id").get_to(snapshot.id);
  j.at("time").get_to(snapshot.time);
  j.at("market_id").get_to(snapshot.market_id);
  snapshot.btc_price = parse_nullable_float_or_nan(j, "btc_price");
  snapshot.price_up = parse_nullable_float_or_nan(j, "price_up");
  snapshot.price_down = parse_nullable_float_or_nan(j, "price_down");

  const auto orderbook_up_it = j.find("orderbook_up");
  snapshot.orderbook_up =
      orderbook_up_it == j.end() || orderbook_up_it->is_null()
          ? IOrderBook{}
          : orderbook_up_it->get<IOrderBook>();

  const auto orderbook_down_it = j.find("orderbook_down");
  snapshot.orderbook_down =
      orderbook_down_it == j.end() || orderbook_down_it->is_null()
          ? IOrderBook{}
          : orderbook_down_it->get<IOrderBook>();
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(SnapshotsResponse, market, snapshots, total,
                                   limit, offset)
} // namespace PolyBacktestApiSchemas

nlohmann::json market_event_to_json(
    const KaroBTCoreData::MarketEvent &market_event);

std::string format_market_event_line(
    const KaroBTCoreData::MarketEvent &market_event);

std::filesystem::path build_market_event_bucket_view_path(
    const std::filesystem::path &bucket_path, bool json_output,
    const std::filesystem::path &current_path);

std::string render_market_event_bucket_text(
    std::uint64_t start_time_ms, std::uint64_t end_time_ms,
    std::span<const KaroBTCoreData::MarketEvent> events);

void copy_market_event(KaroBTCoreData::MarketEvent &dst,
                       const KaroBTCoreData::MarketEvent &src);

inline void copy_to_buffer(char (&dst)[256], const std::string &src) {
  const std::size_t n = std::min(src.size(), sizeof(dst) - 1);
  std::memcpy(dst, src.data(), n);
  dst[n] = '\0';
}

template <std::size_t N>
inline std::string fixed_buffer_to_string(const char (&buffer)[N]) {
  const void *terminator = std::memchr(buffer, '\0', N);
  const std::size_t length =
      terminator == nullptr
          ? N
          : static_cast<std::size_t>(static_cast<const char *>(terminator) -
                                     buffer);
  return std::string(buffer, length);
}

constexpr std::string_view get_base_url(DataSource source);

constexpr std::optional<KaroBTCoreData::MarketEventType>
market_event_type_from_string(std::string_view str);

std::string to_iso8601(std::chrono::system_clock::time_point time_point);

uint64_t to_epoch_milliseconds(std::chrono::system_clock::time_point tp);

uint64_t to_epoch_seconds(std::chrono::system_clock::time_point tp);

uint64_t to_epoch_nanoseconds(std::chrono::system_clock::time_point tp);

uint64_t to_epoch_seconds(const std::string &time_str);

std::chrono::system_clock::time_point to_timepoint(const std::string &time_str);

KaroBTCoreData::MarketEvent make_polymarket_depth_delta_event(
    const KaroBTCoreData::InstrumentId &instrument_id, uint64_t exch_ts,
    double px, double qty, uint16_t ev, std::int8_t token_id);

KaroBTCoreData::MarketEvent
make_polymarket_trade_event(const KaroBTCoreData::InstrumentId &instrument_id,
                            uint64_t exch_ts, double px, double qty, uint16_t ev,
                            std::int8_t token_id);

std::map<double, double> build_polymarket_price_size_map(
    const std::vector<PolyBacktestApiSchemas::Level> &levels);

void append_polymarket_binary_orderbook_depth_deltas(
    std::vector<KaroBTCoreData::MarketEvent> &events,
    const std::vector<PolyBacktestApiSchemas::Level> &prev_levels,
    const std::vector<PolyBacktestApiSchemas::Level> &next_levels,
    const KaroBTCoreData::InstrumentId &instrument_id, uint64_t exch_ts, uint16_t ev,
    std::int8_t token_id);

template <typename Emit>
void _process_polymarket_binary_orderbook_depth_pair_to_diff_delta(
    const PolyBacktestApiSchemas::Market &market,
    const PolyBacktestApiSchemas::SnapshotInner &prev_snapshot,
    const PolyBacktestApiSchemas::SnapshotInner &next_snapshot, Emit emit) {
  using InstrumentId = KaroBTCoreData::InstrumentId;
  using MarketEvent = KaroBTCoreData::MarketEvent;

  InstrumentId up_id{};
  copy_to_buffer(up_id.market_id, market.condition_id);
  copy_to_buffer(up_id.asset_id, market.clob_token_up);

  InstrumentId down_id{};
  copy_to_buffer(down_id.market_id, market.condition_id);
  copy_to_buffer(down_id.asset_id, market.clob_token_down);

  const uint16_t bid_ev = KaroBTCoreData::DEPTH_EVENT |
                          KaroBTCoreData::EXCHANGE_EVENT |
                          KaroBTCoreData::BUY_EVENT;
  const uint16_t ask_ev = KaroBTCoreData::DEPTH_EVENT |
                          KaroBTCoreData::EXCHANGE_EVENT |
                          KaroBTCoreData::SELL_EVENT;

  const auto exch_ts = to_epoch_milliseconds(to_timepoint(next_snapshot.time));
  std::vector<MarketEvent> out_events_buffer;

  // Process 'UP' orderbook
  append_polymarket_binary_orderbook_depth_deltas(
      out_events_buffer, prev_snapshot.orderbook_up.bids,
      next_snapshot.orderbook_up.bids, up_id, exch_ts, bid_ev, UP_TOKEN);
  append_polymarket_binary_orderbook_depth_deltas(
      out_events_buffer, prev_snapshot.orderbook_up.asks,
      next_snapshot.orderbook_up.asks, up_id, exch_ts, ask_ev, UP_TOKEN);

  // Process 'DOWN' orderbook
  append_polymarket_binary_orderbook_depth_deltas(
      out_events_buffer, prev_snapshot.orderbook_down.bids,
      next_snapshot.orderbook_down.bids, down_id, exch_ts, bid_ev, DOWN_TOKEN);
  append_polymarket_binary_orderbook_depth_deltas(
      out_events_buffer, prev_snapshot.orderbook_down.asks,
      next_snapshot.orderbook_down.asks, down_id, exch_ts, ask_ev,
      DOWN_TOKEN);

  for (const auto &event : out_events_buffer) {
    emit(event);
  }
}

/// Process polymarket binary historical L2 orderbook data from polybacktest.
/// link (as of date 20/03/2026):
/// https://docs.polybacktest.com/api-reference/endpoint/get-snapshots?playground=open".
/// Emit synthetic diff delta market event from historical full orderbook
/// snapshots.
template <typename Emit>
void process_polymarket_binary_orderbooks_depth_to_diff_delta(
    const PolyBacktestApiSchemas::Market &market,
    std::span<const PolyBacktestApiSchemas::SnapshotInner> snapshots,
    Emit emit) {
  if (snapshots.size() < 2) {
    return;
  }

  for (std::size_t i = 1; i < snapshots.size(); ++i) {
    _process_polymarket_binary_orderbook_depth_pair_to_diff_delta(
        market, snapshots[i - 1], snapshots[i], emit);
  }
}

/// Process polymarket binary historical L2 trade data from polymarket data-api.
/// Emit synthetic trade market event.
template <typename Emit>
void process_polymarket_binary_orderbooks_trade(
    std::span<const PolymarketApiSchemas::Trade> trades, Emit emit,
    const PolyBacktestApiSchemas::Market *market = nullptr) {
  using MarketEvent = KaroBTCoreData::MarketEvent;
  using InstrumentId = KaroBTCoreData::InstrumentId;
  std::vector<MarketEvent> out_events_buffer;

  for (std::size_t i = 0; i < trades.size(); ++i) {
    const auto side = market_event_type_from_string(trades[i].side);

    if (!side) {
      continue;
    }

    InstrumentId instrument_id{};
    copy_to_buffer(instrument_id.market_id, trades[i].conditionId);
    copy_to_buffer(instrument_id.asset_id, trades[i].asset);

    const uint16_t ev =
        KaroBTCoreData::TRADE_EVENT | KaroBTCoreData::EXCHANGE_EVENT | *side;

    const uint64_t exch_ts = trades[i].timestamp;
    const double px = trades[i].price;
    const double qty = trades[i].size;
    std::int8_t token_id = -1;

    if (market != nullptr) {
      if (trades[i].asset == market->clob_token_up) {
        token_id = UP_TOKEN;
      } else if (trades[i].asset == market->clob_token_down) {
        token_id = DOWN_TOKEN;
      }
    }

    auto market_event = make_polymarket_trade_event(instrument_id, exch_ts, px,
                                                    qty, ev, token_id);

    out_events_buffer.push_back(market_event);
  }

  for (const auto &event : out_events_buffer) {
    emit(event);
  }
}

void build_header(cpr::Session &session,
                  const std::optional<std::string> &api_key);

std::string
build_snapshots_url_params(cpr::Session &session, std::string url,
                           std::chrono::system_clock::time_point start_time,
                           std::chrono::system_clock::time_point end_time,
                           std::optional<unsigned int> limit,
                           std::optional<unsigned int> offset,
                           std::optional<std::string_view> coin = std::nullopt);

std::string
build_market_snapshots_url(cpr::Session &session, std::string_view market_id,
                           std::string_view coin,
                           std::chrono::system_clock::time_point start_time,
                           std::chrono::system_clock::time_point end_time,
                           unsigned int limit, unsigned int offset);

std::string build_trades_url(cpr::Session &session,
                             std::string_view condition_id,
                             std::optional<unsigned int> limit,
                             std::optional<unsigned int> offset);

std::string get_coin_from_slug(std::string_view slug);

std::vector<uint64_t> get_start_epochs_of_interval(uint64_t start_epoch,
                                                   uint64_t end_epoch,
                                                   uint32_t interval_secs);

std::vector<std::string> extract_market_ids(std::string_view response_body);

std::string
format_snapshot_summary(const PolyBacktestApiSchemas::SnapshotInner &snapshot);

std::string format_trades_summary(const PolymarketApiSchemas::Trade &trade);

EpochRange resolve_epoch_range(std::optional<uint64_t> start_seconds,
                               std::optional<uint64_t> end_seconds);

/// Partition a range into contiguous half-open windows: [start_seconds, end_seconds).
std::vector<EpochRange>
split_epoch_range_into_windows(EpochRange epoch_range,
                               uint64_t window_seconds);

std::vector<EpochRange>
split_epoch_range_into_worker_ranges(EpochRange epoch_range,
                                     uint32_t worker_count);

std::filesystem::path
build_worker_output_path(std::string_view slug, EpochRange epoch_range,
                         const std::filesystem::path &data_dir);

std::vector<WorkerFetchPlan>
plan_worker_fetches(std::string_view slug,
                    const std::vector<uint64_t> &start_epochs,
                    EpochRange requested_epoch_range, uint32_t worker_count,
                    uint32_t interval_secs,
                    const std::filesystem::path &data_dir);

std::vector<PolymarketApiSchemas::Trade> filter_trades_by_epoch_range(
    std::span<const PolymarketApiSchemas::Trade> trades,
    EpochRange epoch_range);

/// Fetch condition ids from polymarket gamma api
std::vector<std::string> fetch_live_condition_ids(cpr::Session &session,
                                                  std::string_view slug,
                                                  uint64_t epoch);

/// Fetch market ids from polymarket gamma api
std::vector<std::string> fetch_live_market_ids(cpr::Session &session,
                                               std::string_view slug,
                                               uint64_t epoch);
/// Fetch orderbook snapshot
std::vector<PolyBacktestApiSchemas::SnapshotsResponse> fetch_book_snapshot_data(
    cpr::Session &session, std::string_view slug,
    std::optional<uint64_t> start_epoch_seconds,
    std::optional<uint64_t> end_epoch_seconds,
    std::optional<std::string> api_keys, uint32_t interval_secs);

void fetch_book_snapshot(
    cpr::Session &session, std::string_view slug,
    std::optional<uint64_t> start_epoch_seconds,
    std::optional<uint64_t> end_epoch_seconds,
    std::optional<std::string> api_keys, uint32_t interval_secs);

/// Fetch trades
void fetch_trades(
    cpr::Session &session, std::string_view slug,
    std::optional<uint64_t> start_epoch_seconds,
    std::optional<uint64_t> end_epoch_seconds,
    uint32_t interval_secs);

std::vector<PolymarketApiSchemas::Trade>
fetch_trade_data_for_condition(cpr::Session &session,
                               std::string_view condition_id);

/// Combining polymarket snapshots and trades data into one stream of MarketEvent
std::vector<KaroBTCoreData::MarketEvent> build_polymarket_market_events(
    const std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
        &snapshot_pages,
    const std::unordered_map<std::string,
                             std::vector<PolymarketApiSchemas::Trade>>
        &trades_by_condition);

std::vector<KaroBTCoreData::MarketEvent>
merge_windowed_market_events(
    const std::vector<std::vector<KaroBTCoreData::MarketEvent>>
        &windowed_market_events);

/// Fetch market events from ISO 8601 UTC time strings.
std::vector<KaroBTCoreData::MarketEvent> fetch_polymarket_market_events(
    std::string_view slug, std::optional<std::string> start_time,
    std::optional<std::string> end_time, std::optional<std::string> api_key,
    uint32_t interval_secs);

std::vector<KaroBTCoreData::MarketEvent> fetch_polymarket_market_events(
    cpr::Session &session, std::string_view slug,
    std::optional<uint64_t> start_epoch_seconds,
    std::optional<uint64_t> end_epoch_seconds,
    std::optional<std::string> api_key, uint32_t interval_secs);

std::vector<std::filesystem::path>
spawn_workers(std::string_view slug, std::optional<std::string> start_time,
              std::optional<std::string> end_time,
              std::optional<uint32_t> num_of_threads,
              std::optional<std::string> api_key, uint32_t interval_secs);

std::pair<KaroBTCoreData::MarketEvent, KaroBTCoreData::MarketEvent>
parse_snapshot(PolyBacktestApiSchemas::SnapshotInner &snapshot);

std::vector<KaroBTCoreData::MarketEvent>
parse_trade(std::span<const PolymarketApiSchemas::Trade> trades);

std::vector<KaroBTCoreData::MarketEvent>
parse_polymarket_binary_orderbooks_depth(
    const PolyBacktestApiSchemas::SnapshotsResponse &snapshots);

std::vector<KaroBTCoreData::MarketEvent>
parse_polymarket_binary_orderbooks_depth(
    const PolyBacktestApiSchemas::SnapshotsResponse &snapshots,
    std::span<const PolymarketApiSchemas::Trade> trades);
