#include "loader.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fcntl.h> // For open()
#include <filesystem>
#include <format>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <sys/mman.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h> // For close(), ftruncate()
#include <unordered_set>
#include <utility>
#include <vector>

using json = nlohmann::json;
using InstrumentId = KaroBTCoreData::InstrumentId;
using MarketEvent = KaroBTCoreData::MarketEvent;

nlohmann::json market_event_to_json(const MarketEvent &market_event) {
  return json{
      {"market_id", fixed_buffer_to_string(market_event.instrument_id.market_id)},
      {"asset_id", fixed_buffer_to_string(market_event.instrument_id.asset_id)},
      {"exch_ts", market_event.exch_ts},
      {"local_ts", market_event.local_ts},
      {"order_id", market_event.order_id},
      {"ival", market_event.ival},
      {"px", market_event.px},
      {"qty", market_event.qty},
      {"fval", market_event.fval},
      {"ev", market_event.ev},
  };
}

std::string format_market_event_line(const MarketEvent &market_event) {
  return std::format(
      "market_id={} asset_id={} exch_ts={} local_ts={} order_id={} ival={} "
      "px={} qty={} fval={} ev={}",
      fixed_buffer_to_string(market_event.instrument_id.market_id),
      fixed_buffer_to_string(market_event.instrument_id.asset_id),
      market_event.exch_ts, market_event.local_ts, market_event.order_id,
      market_event.ival, market_event.px, market_event.qty, market_event.fval,
      market_event.ev);
}

std::filesystem::path build_market_event_bucket_view_path(
    const std::filesystem::path &bucket_path, bool json_output,
    const std::filesystem::path &current_path) {
  const auto resolved_bucket_path =
      bucket_path.is_absolute() ? bucket_path : current_path / bucket_path;

  std::filesystem::path data_dir;
  for (auto cursor = resolved_bucket_path.parent_path(); !cursor.empty();
       cursor = cursor.parent_path()) {
    if (cursor.filename() == "data") {
      data_dir = cursor;
      break;
    }
  }

  if (data_dir.empty()) {
    data_dir = current_path / "data";
  }

  auto view_filename = resolved_bucket_path.filename();
  view_filename.replace_extension(json_output ? ".json" : ".txt");

  return data_dir / "views" / view_filename;
}

std::string render_market_event_bucket_text(
    std::uint64_t start_time_ms, std::uint64_t end_time_ms,
    std::span<const MarketEvent> events) {
  std::ostringstream output;
  output << "start_time_ms=" << start_time_ms << '\n';
  output << "end_time_ms=" << end_time_ms << '\n';
  output << "events_written=" << events.size() << '\n';

  for (std::size_t i = 0; i < events.size(); ++i) {
    output << '[' << i << "] " << format_market_event_line(events[i]) << '\n';
  }

  return output.str();
}

void copy_market_event(MarketEvent &dst, const MarketEvent &src) {
  dst.instrument_id = src.instrument_id;
  dst.exch_ts = src.exch_ts;
  dst.local_ts = src.local_ts;
  dst.order_id = src.order_id;
  dst.ival = src.ival;
  dst.px = src.px;
  dst.qty = src.qty;
  dst.fval = src.fval;
  dst.ev = src.ev;
}

constexpr std::string_view get_base_url(DataSource source) {
  using namespace std::string_view_literals;
  switch (source) {
  case DataSource::PolymarketCLOB:
    return "https://clob.polymarket.com"sv;
  case DataSource::Polybacktest:
    return "https://api.polybacktest.com/v2"sv;
  case DataSource::PolymarketData:
    return "https://data-api.polymarket.com"sv;
  case DataSource::PolymarketGamma:
    return "https://gamma-api.polymarket.com"sv;
  }
  return ""sv;
}

constexpr std::optional<KaroBTCoreData::MarketEventType>
market_event_type_from_string(std::string_view str) {
  if (str == "buy" || str == "BUY" || str == "Buy") {
    return KaroBTCoreData::BUY_EVENT;
  }
  if (str == "sell" || str == "SELL" || str == "Sell") {
    return KaroBTCoreData::SELL_EVENT;
  }

  return std::nullopt;
}

std::string to_iso8601(std::chrono::system_clock::time_point time_point) {
  auto sec = std::chrono::time_point_cast<std::chrono::seconds>(time_point);
  return std::format("{:%Y-%m-%dT%H:%M:%SZ}", sec);
}

uint64_t to_epoch_milliseconds(std::chrono::system_clock::time_point tp) {
  auto duration = tp.time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(duration)
      .count();
}

uint64_t to_epoch_seconds(std::chrono::system_clock::time_point tp) {
  auto duration = tp.time_since_epoch();
  return std::chrono::duration_cast<std::chrono::seconds>(duration).count();
}

uint64_t to_epoch_nanoseconds(std::chrono::system_clock::time_point tp) {
  auto duration = tp.time_since_epoch();
  return std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
}

std::chrono::system_clock::time_point
to_timepoint(const std::string &time_str) {
  std::string normalized = time_str;
  if (normalized.size() >= 19) {
    if (normalized[10] == 'T') {
      normalized[10] = ' ';
    }
    normalized.resize(19);
  }

  std::tm result{};
  std::istringstream ss{normalized};

  ss >> std::get_time(&result, "%Y-%m-%d %H:%M:%S");

  if (ss.fail()) {
    throw std::runtime_error("Failed to parse time string: " + time_str);
  }

  auto tp = std::chrono::system_clock::from_time_t(std::mktime(&result));
  return tp;
}

uint64_t to_epoch_seconds(const std::string &time_str) {
  if (time_str.size() != 20 || time_str[10] != 'T' || time_str[19] != 'Z') {
    throw std::runtime_error("Expected strict UTC ISO 8601 timestamp: " +
                             time_str);
  }

  const auto is_digit = [](char ch) {
    return std::isdigit(static_cast<unsigned char>(ch)) != 0;
  };

  const auto require_digits = [&](std::size_t pos, std::size_t count) {
    return std::all_of(
        time_str.begin() + static_cast<std::ptrdiff_t>(pos),
        time_str.begin() + static_cast<std::ptrdiff_t>(pos + count), is_digit);
  };

  if (!require_digits(0, 4) || !require_digits(5, 2) || !require_digits(8, 2) ||
      !require_digits(11, 2) || !require_digits(14, 2) ||
      !require_digits(17, 2) || time_str[4] != '-' || time_str[7] != '-' ||
      time_str[10] != 'T' || time_str[13] != ':' || time_str[16] != ':' ||
      time_str[19] != 'Z') {
    throw std::runtime_error("Expected strict UTC ISO 8601 timestamp: " +
                             time_str);
  }

  const int year = std::stoi(time_str.substr(0, 4));
  const int month = std::stoi(time_str.substr(5, 2));
  const int day = std::stoi(time_str.substr(8, 2));
  const int hour = std::stoi(time_str.substr(11, 2));
  const int minute = std::stoi(time_str.substr(14, 2));
  const int second = std::stoi(time_str.substr(17, 2));

  const bool is_leap_year =
      (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
  const auto days_in_month = [&](int m) {
    switch (m) {
    case 1:
    case 3:
    case 5:
    case 7:
    case 8:
    case 10:
    case 12:
      return 31;
    case 4:
    case 6:
    case 9:
    case 11:
      return 30;
    case 2:
      return is_leap_year ? 29 : 28;
    default:
      return 0;
    }
  };

  if (month < 1 || month > 12 || day < 1 || day > days_in_month(month) ||
      hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 ||
      second > 59) {
    throw std::runtime_error("Invalid UTC calendar timestamp: " + time_str);
  }

  std::tm result{};
  result.tm_year = year - 1900;
  result.tm_mon = month - 1;
  result.tm_mday = day;
  result.tm_hour = hour;
  result.tm_min = minute;
  result.tm_sec = second;

#if defined(_WIN32)
  const std::time_t epoch_time = _mkgmtime(&result);
#else
  const std::time_t epoch_time = timegm(&result);
#endif
  if (epoch_time == static_cast<std::time_t>(-1)) {
    throw std::runtime_error("Failed to convert UTC timestamp: " + time_str);
  }

  return static_cast<uint64_t>(epoch_time);
}

MarketEvent make_polymarket_depth_delta_event(const InstrumentId &instrument_id,
                                              uint64_t exch_ts, double px,
                                              double qty, uint16_t ev,
                                              std::int8_t token_id) {
  const std::int8_t side =
      (ev & KaroBTCoreData::BUY_EVENT) != 0 ? BID : ASK;
  return MarketEvent{
      .ev = ev,
      .instrument_id = instrument_id,
      .exch_ts = exch_ts,
      .local_ts = exch_ts + 100,
      .px = px,
      .qty = qty,
      .order_id = 0,
      .ival = 0,
      .fval = 0.0,
      .side = side,
      .token_id = token_id,
  };
}

MarketEvent
make_polymarket_trade_event(const KaroBTCoreData::InstrumentId &instrument_id,
                            uint64_t exch_ts, double px, double qty,
                            uint16_t ev, std::int8_t token_id) {
  const std::int8_t side =
      (ev & KaroBTCoreData::BUY_EVENT) != 0 ? BID : ASK;
  return MarketEvent{.ev = ev,
                     .instrument_id = instrument_id,
                     .exch_ts = exch_ts,
                     .local_ts = exch_ts + 100,
                     .px = px,
                     .qty = qty,
                     .order_id = 0,
                     .ival = 0,
                     .fval = 0.0,
                     .side = side,
                     .token_id = token_id};
}

MarketEvent
make_polymarket_depth_snapshot_event(const InstrumentId &instrument_id,
                                     uint64_t exch_ts, double px, double qty,
                                     uint16_t ev, std::int8_t token_id) {
  const std::int8_t side =
      (ev & KaroBTCoreData::BUY_EVENT) != 0 ? BID : ASK;
  return MarketEvent{
      .ev = ev,
      .instrument_id = instrument_id,
      .exch_ts = exch_ts,
      .local_ts = exch_ts + 100,
      .px = px,
      .qty = qty,
      .order_id = 0,
      .ival = 0,
      .fval = 0.0,
      .side = side,
      .token_id = token_id,
  };
}

void append_with_source_sequence(std::vector<MarketEvent> &events,
                                 MarketEvent event) {
  event.ival = events.size();
  events.push_back(std::move(event));
}

std::optional<PolyBacktestApiSchemas::Level>
find_best_bid(const std::vector<PolyBacktestApiSchemas::Level> &levels) {
  std::optional<PolyBacktestApiSchemas::Level> best_level;
  for (const auto &level : levels) {
    if (level.size <= 0.0f) {
      continue;
    }
    if (!best_level || level.price > best_level->price) {
      best_level = level;
    }
  }

  return best_level;
}

std::optional<PolyBacktestApiSchemas::Level>
find_best_ask(const std::vector<PolyBacktestApiSchemas::Level> &levels) {
  std::optional<PolyBacktestApiSchemas::Level> best_level;
  for (const auto &level : levels) {
    if (level.size <= 0.0f) {
      continue;
    }
    if (!best_level || level.price < best_level->price) {
      best_level = level;
    }
  }

  return best_level;
}

void append_best_book_snapshot_events(
    std::vector<MarketEvent> &events, const InstrumentId &instrument_id,
    const PolyBacktestApiSchemas::IOrderBook &orderbook, uint64_t exch_ts,
    std::int8_t token_id) {
  const uint16_t bid_ev =
      KaroBTCoreData::DEPTH_EVENT | KaroBTCoreData::SNAPSHOT_EVENT |
      KaroBTCoreData::EXCHANGE_EVENT | KaroBTCoreData::BUY_EVENT;
  const uint16_t ask_ev =
      KaroBTCoreData::DEPTH_EVENT | KaroBTCoreData::SNAPSHOT_EVENT |
      KaroBTCoreData::EXCHANGE_EVENT | KaroBTCoreData::SELL_EVENT;

  if (const auto best_bid = find_best_bid(orderbook.bids)) {
    append_with_source_sequence(
        events, make_polymarket_depth_snapshot_event(instrument_id, exch_ts,
                                                     best_bid->price,
                                                     best_bid->size, bid_ev,
                                                     token_id));
  }

  if (const auto best_ask = find_best_ask(orderbook.asks)) {
    append_with_source_sequence(
        events, make_polymarket_depth_snapshot_event(instrument_id, exch_ts,
                                                     best_ask->price,
                                                     best_ask->size, ask_ev,
                                                     token_id));
  }
}

uint8_t market_event_priority(const MarketEvent &event) {
  if ((event.ev & KaroBTCoreData::TRADE_EVENT) != 0) {
    return 0;
  }
  if ((event.ev & KaroBTCoreData::SNAPSHOT_EVENT) != 0) {
    return 1;
  }
  return 2;
}

void sort_market_events(std::vector<MarketEvent> &events) {
  std::sort(events.begin(), events.end(),
            [](const MarketEvent &lhs, const MarketEvent &rhs) {
              if (lhs.local_ts != rhs.local_ts) {
                return lhs.local_ts < rhs.local_ts;
              }

              const auto lhs_priority = market_event_priority(lhs);
              const auto rhs_priority = market_event_priority(rhs);
              if (lhs_priority != rhs_priority) {
                return lhs_priority < rhs_priority;
              }

              return lhs.ival < rhs.ival;
            });
}

void append_snapshot_events(
    std::vector<MarketEvent> &events,
    const PolyBacktestApiSchemas::SnapshotsResponse &snapshots) {
  InstrumentId up_id{};
  copy_to_buffer(up_id.market_id, snapshots.market.condition_id);
  copy_to_buffer(up_id.asset_id, snapshots.market.clob_token_up);

  InstrumentId down_id{};
  copy_to_buffer(down_id.market_id, snapshots.market.condition_id);
  copy_to_buffer(down_id.asset_id, snapshots.market.clob_token_down);

  for (const auto &snapshot : snapshots.snapshots) {
    const auto exch_ts = to_epoch_milliseconds(to_timepoint(snapshot.time));
    append_best_book_snapshot_events(events, up_id, snapshot.orderbook_up,
                                     exch_ts, UP_TOKEN);
    append_best_book_snapshot_events(events, down_id, snapshot.orderbook_down,
                                     exch_ts, DOWN_TOKEN);
  }
}

std::map<double, double> build_polymarket_price_size_map(
    const std::vector<PolyBacktestApiSchemas::Level> &levels) {
  std::map<double, double> price_to_size;
  for (const auto &level : levels) {
    price_to_size[level.price] = level.size;
  }

  return price_to_size;
}

void append_polymarket_binary_orderbook_depth_deltas(
    std::vector<MarketEvent> &events,
    const std::vector<PolyBacktestApiSchemas::Level> &prev_levels,
    const std::vector<PolyBacktestApiSchemas::Level> &next_levels,
    const InstrumentId &instrument_id, uint64_t exch_ts, uint16_t ev,
    std::int8_t token_id) {
  constexpr double tolerance = 1e-9;
  const auto prev_map = build_polymarket_price_size_map(prev_levels);
  const auto next_map = build_polymarket_price_size_map(next_levels);

  for (const auto &[px, prev_size] : prev_map) {
    const auto next_it = next_map.find(px);
    const auto next_size = next_it == next_map.end() ? 0.0 : next_it->second;
    if (std::abs(next_size - prev_size) > tolerance) {
      events.push_back(make_polymarket_depth_delta_event(instrument_id, exch_ts,
                                                         px, next_size, ev,
                                                         token_id));
    }
  }

  for (const auto &[px, next_size] : next_map) {
    if (prev_map.contains(px)) {
      continue;
    }
    if (std::abs(next_size) > tolerance) {
      events.push_back(make_polymarket_depth_delta_event(instrument_id, exch_ts,
                                                         px, next_size, ev,
                                                         token_id));
    }
  }
}

void build_header(cpr::Session &session,
                  const std::optional<std::string> &api_key) {
  cpr::Header headers = {{"Accept", "application/json"}};
  if (api_key) {
    headers.insert({"X-API-Key", *api_key});
  }
  session.SetHeader(headers);
}

std::string
build_snapshots_url_params(cpr::Session &session, std::string url,
                           std::chrono::system_clock::time_point start_time,
                           std::chrono::system_clock::time_point end_time,
                           std::optional<unsigned int> limit,
                           std::optional<unsigned int> offset,
                           std::optional<std::string_view> coin) {

  auto limit_ = limit.value_or(100);
  auto offset_ = offset.value_or(0);

  auto start_str = to_iso8601(start_time);
  auto end_str = to_iso8601(end_time);

  session.SetUrl(cpr::Url{std::move(url)});

  cpr::Parameters params{{"start_time", start_str},
                         {"end_time", end_str},
                         {"include_orderbook", "true"},
                         {"limit", std::to_string(limit_)},
                         {"offset", std::to_string(offset_)}};

  if (coin) {
    params.Add({"coin", std::string{*coin}});
  }

  session.SetParameters(std::move(params));

  return session.GetFullRequestUrl();
}

std::string
build_market_snapshots_url(cpr::Session &session, std::string_view market_id,
                           std::string_view coin,
                           std::chrono::system_clock::time_point start_time,
                           std::chrono::system_clock::time_point end_time,
                           unsigned int limit, unsigned int offset) {
  auto url = std::format("{}/markets/{}/snapshots",
                         get_base_url(DataSource::Polybacktest), market_id);

  return build_snapshots_url_params(session, std::move(url), start_time,
                                    end_time, limit, offset, coin);
}

std::string build_trades_url(cpr::Session &session,
                             std::string_view condition_id,
                             std::optional<unsigned int> limit,
                             std::optional<unsigned int> offset) {
  auto url = std::format("{}/trades", get_base_url(DataSource::PolymarketData));

  auto limit_ = limit.value_or(100);
  auto offset_ = offset.value_or(0);

  session.SetUrl(cpr::Url{std::move(url)});

  cpr::Parameters params{{"takerOnly", "false"},
                         {"market", std::string(condition_id)},
                         {"limit", std::to_string(limit_)},
                         {"offset", std::to_string(offset_)}};

  session.SetParameters(std::move(params));

  return session.GetFullRequestUrl();
}

std::string get_coin_from_slug(std::string_view slug) {
  const auto separator = slug.find('-');
  const auto coin_slug =
      separator == std::string_view::npos ? slug : slug.substr(0, separator);

  std::string coin{coin_slug};
  for (auto &ch : coin) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  }

  return coin;
}

std::vector<uint64_t> get_start_epochs_of_interval(uint64_t start_epoch,
                                                   uint64_t end_epoch,
                                                   uint32_t interval_secs) {
  std::vector<uint64_t> results;
  if (interval_secs == 0U || start_epoch >= end_epoch) {
    return results;
  }

  uint64_t current_epoch = (start_epoch / interval_secs) * interval_secs;

  while (current_epoch < end_epoch) {
    results.push_back(current_epoch);
    current_epoch += interval_secs;
  }

  return results;
}

std::vector<std::string> extract_market_ids(std::string_view response_body) {
  auto data = json::parse(response_body)
                  .get<PolymarketApiSchemas::PolymarketResponse>();

  std::vector<std::string> extracted_ids;
  extracted_ids.reserve(data.markets.size());

  for (const auto &market : data.markets) {
    extracted_ids.push_back(market.id);
  }

  return extracted_ids;
}

std::vector<std::string> extract_condition_ids(std::string_view response_body) {
  auto data = json::parse(response_body)
                  .get<PolymarketApiSchemas::PolymarketResponse>();

  std::vector<std::string> extracted_ids;
  extracted_ids.reserve(data.markets.size());

  for (const auto &market : data.markets) {
    extracted_ids.push_back(market.conditionId);
  }

  return extracted_ids;
}

std::string
format_snapshot_summary(const PolyBacktestApiSchemas::SnapshotInner &snapshot) {
  return std::format(
      "snapshot id={} market={} time={} btc_price={} price_up={} price_down={}",
      snapshot.id, snapshot.market_id, snapshot.time, snapshot.btc_price,
      snapshot.price_up, snapshot.price_down);
}

std::string format_trades_summary(const PolymarketApiSchemas::Trade &trade) {
  return std::format("trade condition_id={} timestamp={} side={} asset={} "
                     "size={:.6f} price={:.4f}",
                     trade.conditionId, trade.timestamp, trade.side,
                     trade.asset, trade.size, trade.price);
}

std::vector<std::string> fetch_live_market_ids(cpr::Session &session,
                                               std::string_view slug,
                                               uint64_t epoch) {

  std::vector<std::string> extracted_ids;
  auto gamma_url = get_base_url(DataSource::PolymarketGamma);

  session.SetUrl(
      cpr::Url{std::format("{}/events/slug/{}-{}", gamma_url, slug, epoch)});

  session.SetParameters({});

  cpr::Response response = session.Get();

  if (response.status_code != 200) {
    std::cerr << "API Error " << response.status_code << ": " << response.text
              << '\n';
    return extracted_ids;
  }

  try {
    extracted_ids = extract_market_ids(response.text);

    std::cout << "Successfully extracted " << extracted_ids.size()
              << " market IDs.\n";

  } catch (const json::exception &e) {
    std::cerr << "Failed to parse Market IDs: " << e.what() << '\n';
  }

  return extracted_ids;
}

std::vector<std::string> fetch_live_condition_ids(cpr::Session &session,
                                                  std::string_view slug,
                                                  uint64_t epoch) {

  std::vector<std::string> extracted_ids;
  auto gamma_url = get_base_url(DataSource::PolymarketGamma);

  session.SetUrl(
      cpr::Url{std::format("{}/events/slug/{}-{}", gamma_url, slug, epoch)});

  session.SetParameters({});

  cpr::Response response = session.Get();

  if (response.status_code != 200) {
    std::cerr << "API Error " << response.status_code << ": " << response.text
              << '\n';
    return extracted_ids;
  }

  try {
    extracted_ids = extract_condition_ids(response.text);

    std::cout << "Successfully extracted " << extracted_ids.size()
              << " condition IDs.\n";

  } catch (const json::exception &e) {
    std::cerr << "Failed to parse Condition IDs: " << e.what() << '\n';
  }

  return extracted_ids;
}

EpochRange resolve_epoch_range(std::optional<uint64_t> start_seconds,
                               std::optional<uint64_t> end_seconds) {
  const uint64_t resolved_end_seconds =
      end_seconds.value_or(to_epoch_seconds(std::chrono::system_clock::now()));
  const uint64_t retention_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(
          HistoricalScale::RETENTIAL_DURATION_DAYS)
          .count();
  const uint64_t resolved_start_seconds =
      start_seconds.value_or(resolved_end_seconds > retention_seconds
                                 ? resolved_end_seconds - retention_seconds
                                 : 0U);

  return {
      .start_seconds = resolved_start_seconds,
      .end_seconds = resolved_end_seconds,
  };
}

std::vector<EpochRange>
split_epoch_range_into_windows(EpochRange epoch_range,
                               uint64_t window_seconds) {
  std::vector<EpochRange> windows;

  if (window_seconds == 0 ||
      epoch_range.start_seconds >= epoch_range.end_seconds) {
    return windows;
  }

  uint64_t window_start = epoch_range.start_seconds;
  while (window_start < epoch_range.end_seconds) {
    const uint64_t window_end =
        std::min(window_start + window_seconds, epoch_range.end_seconds);
    windows.push_back(EpochRange{
        .start_seconds = window_start,
        .end_seconds = window_end,
    });
    window_start = window_end;
  }

  return windows;
}

std::vector<EpochRange>
split_epoch_range_into_worker_ranges(EpochRange epoch_range,
                                     uint32_t worker_count) {
  std::vector<EpochRange> worker_ranges;

  if (worker_count == 0 ||
      epoch_range.start_seconds >= epoch_range.end_seconds) {
    return worker_ranges;
  }

  const uint64_t total_seconds =
      epoch_range.end_seconds - epoch_range.start_seconds;
  const uint64_t effective_worker_count =
      std::min<uint64_t>(worker_count, total_seconds);

  if (effective_worker_count == 0) {
    return worker_ranges;
  }

  const uint64_t base_window_size = total_seconds / effective_worker_count;
  const uint64_t remainder = total_seconds % effective_worker_count;

  worker_ranges.reserve(static_cast<std::size_t>(effective_worker_count));

  uint64_t window_start = epoch_range.start_seconds;
  for (uint64_t worker_index = 0; worker_index < effective_worker_count;
       ++worker_index) {
    const uint64_t window_size =
        base_window_size + (worker_index < remainder ? 1U : 0U);
    const uint64_t window_end = window_start + window_size;
    worker_ranges.push_back(EpochRange{
        .start_seconds = window_start,
        .end_seconds = window_end,
    });
    window_start = window_end;
  }

  return worker_ranges;
}

std::filesystem::path
build_worker_output_path(std::string_view slug, EpochRange epoch_range,
                         const std::filesystem::path &data_dir) {
  return data_dir /
         std::format("{}-{}-{}", slug, epoch_range.start_seconds,
                     epoch_range.end_seconds);
}

std::vector<WorkerFetchPlan>
plan_worker_fetches(std::string_view slug,
                    const std::vector<uint64_t> &start_epochs,
                    EpochRange requested_epoch_range, uint32_t worker_count,
                    uint32_t interval_secs,
                    const std::filesystem::path &data_dir) {
  std::vector<WorkerFetchPlan> plans;

  if (worker_count == 0U || start_epochs.empty() ||
      requested_epoch_range.start_seconds >= requested_epoch_range.end_seconds) {
    return plans;
  }

  const uint64_t effective_worker_count =
      std::min<uint64_t>(worker_count, start_epochs.size());
  const uint64_t base_slice_size =
      start_epochs.size() / effective_worker_count;
  const uint64_t remainder = start_epochs.size() % effective_worker_count;

  plans.reserve(static_cast<std::size_t>(effective_worker_count));

  auto slice_begin = start_epochs.begin();
  for (uint64_t worker_index = 0; worker_index < effective_worker_count;
       ++worker_index) {
    const uint64_t slice_size =
        base_slice_size + (worker_index < remainder ? 1U : 0U);
    auto slice_end = slice_begin + static_cast<std::ptrdiff_t>(slice_size);
    std::vector<uint64_t> worker_start_epochs(slice_begin, slice_end);
    const EpochRange worker_epoch_range{
        .start_seconds = worker_start_epochs.front(),
        .end_seconds = worker_start_epochs.back() + interval_secs,
    };
    const EpochRange worker_fetch_range{
        .start_seconds = std::max(requested_epoch_range.start_seconds,
                                  worker_epoch_range.start_seconds),
        .end_seconds = std::min(requested_epoch_range.end_seconds,
                                worker_epoch_range.end_seconds),
    };
    plans.push_back(WorkerFetchPlan{
        .start_epochs = std::move(worker_start_epochs),
        .epoch_range = worker_epoch_range,
        .fetch_range = worker_fetch_range,
        .output_path = build_worker_output_path(slug, worker_fetch_range,
                                                data_dir),
    });
    slice_begin = slice_end;
  }

  return plans;
}

std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
fetch_book_snapshot_data(cpr::Session &session, std::string_view slug,
                         std::optional<uint64_t> start_epoch_seconds,
                         std::optional<uint64_t> end_epoch_seconds,
                         std::optional<std::string> api_keys,
                         uint32_t interval_secs) {

  std::vector<PolyBacktestApiSchemas::SnapshotsResponse> fetched_snapshots;
  const auto epoch_range =
      resolve_epoch_range(start_epoch_seconds, end_epoch_seconds);
  const auto start_time = std::chrono::system_clock::time_point{
      std::chrono::seconds{epoch_range.start_seconds}};
  const auto end_time = std::chrono::system_clock::time_point{
      std::chrono::seconds{epoch_range.end_seconds}};

  std::vector<uint64_t> start_epochs = get_start_epochs_of_interval(
      epoch_range.start_seconds, epoch_range.end_seconds, interval_secs);

  build_header(session, api_keys);

  constexpr uint32_t limit = 100;
  const auto coin = get_coin_from_slug(slug);
  std::unordered_set<std::string> seen_market_ids;

  for (const auto start_epoch : start_epochs) {
    auto market_ids = fetch_live_market_ids(session, slug, start_epoch);

    if (market_ids.empty()) {
      std::cout << "No market IDs found for slug=" << slug
                << " epoch=" << start_epoch << '\n';
      continue;
    }

    std::cout << "Discovered " << market_ids.size() << " market IDs for epoch "
              << start_epoch << '\n';

    for (const auto &market_id : market_ids) {
      if (!seen_market_ids.insert(market_id).second) {
        continue;
      }

      uint32_t offset = 0;

      while (true) {
        auto url = build_market_snapshots_url(
            session, market_id, coin, start_time, end_time, limit, offset);
        cpr::Response response = session.Get();

        if (response.status_code != 200) {
          std::cerr << "API Error " << response.status_code << ": "
                    << response.text << " market_id=" << market_id
                    << " URL: " << url << '\n';
          return fetched_snapshots;
        }

        try {
          auto parsed_data =
              nlohmann::json::parse(response.text)
                  .get<PolyBacktestApiSchemas::SnapshotsResponse>();
          const auto snapshot_count = parsed_data.snapshots.size();

          if (snapshot_count == 0) {
            std::cout << "No snapshots found for market_id=" << market_id
                      << '\n';
            break;
          }

          std::cout << "Fetched " << snapshot_count
                    << " snapshots for market_id=" << market_id
                    << " offset=" << offset << '\n';

          fetched_snapshots.push_back(std::move(parsed_data));

          if (snapshot_count < limit) {
            break;
          }

          // For DBG, will need to be removed
          if (offset > 2000) {
            return fetched_snapshots;
          }

          offset += limit;

        } catch (const nlohmann::json::exception &e) {
          std::cerr << "JSON parse error for market_id=" << market_id << ": "
                    << e.what() << "\n";
          return fetched_snapshots;
        }
      }
    }
  }

  return fetched_snapshots;
}

void fetch_book_snapshot(cpr::Session &session, std::string_view slug,
                         std::optional<uint64_t> start_epoch_seconds,
                         std::optional<uint64_t> end_epoch_seconds,
                         std::optional<std::string> api_keys,
                         uint32_t interval_secs) {
  auto fetched_snapshots =
      fetch_book_snapshot_data(session, slug, start_epoch_seconds,
                               end_epoch_seconds, api_keys, interval_secs);

  for (const auto &page : fetched_snapshots) {
    for (const auto &snapshot : page.snapshots) {
      std::cout << format_snapshot_summary(snapshot) << '\n';
    }
  }
}

void fetch_trades(cpr::Session &session, std::string_view slug,
                  std::optional<uint64_t> start_epoch_seconds,
                  std::optional<uint64_t> end_epoch_seconds,
                  uint32_t interval_secs) {
  const auto epoch_range =
      resolve_epoch_range(start_epoch_seconds, end_epoch_seconds);

  std::vector<uint64_t> start_epochs = get_start_epochs_of_interval(
      epoch_range.start_seconds, epoch_range.end_seconds, interval_secs);

  constexpr uint32_t limit = 100;
  std::unordered_set<std::string> seen_market_ids;

  for (const auto &start_epoch : start_epochs) {
    auto condition_ids = fetch_live_condition_ids(session, slug, start_epoch);

    if (condition_ids.empty()) {
      std::cout << "No conditions IDs found for slug=" << slug
                << " epoch=" << start_epoch << '\n';
      return;
    }

    std::cout << "Discovered " << condition_ids.size()
              << " market IDs for epoch " << start_epoch << '\n';
    for (const auto &condition_id : condition_ids) {
      if (!seen_market_ids.insert(condition_id).second) {
        continue;
      }

      const auto parsed_data =
          fetch_trade_data_for_condition(session, condition_id);
      if (parsed_data.empty()) {
        std::cout << "No trades found for condition_id=" << condition_id
                  << '\n';
        continue;
      }

      std::cout << "Fetched " << parsed_data.size()
                << " trades for condition_id=" << condition_id << '\n';
      for (const auto &trade : parsed_data) {
        std::cout << format_trades_summary(trade) << '\n';
      }
    }
  }
}

std::vector<PolymarketApiSchemas::Trade>
fetch_trade_data_for_condition(cpr::Session &session,
                               std::string_view condition_id) {
  constexpr uint32_t limit = 100;
  uint32_t offset = 0;
  std::vector<PolymarketApiSchemas::Trade> fetched_trades;

  while (true) {
    auto url = build_trades_url(session, condition_id, limit, offset);
    cpr::Response response = session.Get();

    if (response.status_code != 200) {
      std::cerr << "API Error " << response.status_code << ": " << response.text
                << " condition_id=" << condition_id << " URL: " << url << '\n';
      return fetched_trades;
    }

    try {
      auto parsed_data = nlohmann::json::parse(response.text)
                             .get<std::vector<PolymarketApiSchemas::Trade>>();

      if (parsed_data.empty()) {
        break;
      }

      fetched_trades.insert(fetched_trades.end(),
                            std::make_move_iterator(parsed_data.begin()),
                            std::make_move_iterator(parsed_data.end()));

      if (parsed_data.size() < limit ||
          offset + limit >= HistoricalScale::MAX_OFFSET_CAPACITY) {
        break;
      }

      offset += limit;
    } catch (const nlohmann::json::exception &e) {
      std::cerr << "JSON parse error for condition_id=" << condition_id << ": "
                << e.what() << "\n";
      return fetched_trades;
    }
  }

  return fetched_trades;
}

namespace {

std::unordered_map<std::string, PolyBacktestApiSchemas::SnapshotsResponse>
group_snapshot_pages_by_condition_id(
    const std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
        &snapshot_pages);

std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
fetch_book_snapshot_data_from_epochs(
    cpr::Session &session, std::string_view slug,
    const std::vector<uint64_t> &start_epochs, const EpochRange &fetch_range,
    const std::optional<std::string> &api_keys) {
  std::vector<PolyBacktestApiSchemas::SnapshotsResponse> fetched_snapshots;
  if (start_epochs.empty() ||
      fetch_range.start_seconds >= fetch_range.end_seconds) {
    return fetched_snapshots;
  }

  const auto start_time = std::chrono::system_clock::time_point{
      std::chrono::seconds{fetch_range.start_seconds}};
  const uint64_t inclusive_end_seconds =
      fetch_range.end_seconds > fetch_range.start_seconds
          ? fetch_range.end_seconds - 1U
          : fetch_range.end_seconds;
  const auto end_time = std::chrono::system_clock::time_point{
      std::chrono::seconds{inclusive_end_seconds}};

  build_header(session, api_keys);

  constexpr uint32_t limit = 100;
  const auto coin = get_coin_from_slug(slug);
  std::unordered_set<std::string> seen_market_ids;

  for (const auto start_epoch : start_epochs) {
    auto market_ids = fetch_live_market_ids(session, slug, start_epoch);

    if (market_ids.empty()) {
      std::cout << "No market IDs found for slug=" << slug
                << " epoch=" << start_epoch << '\n';
      continue;
    }

    std::cout << "Discovered " << market_ids.size() << " market IDs for epoch "
              << start_epoch << '\n';

    for (const auto &market_id : market_ids) {
      if (!seen_market_ids.insert(market_id).second) {
        continue;
      }

      uint32_t offset = 0;

      while (true) {
        auto url = build_market_snapshots_url(
            session, market_id, coin, start_time, end_time, limit, offset);
        cpr::Response response = session.Get();

        if (response.status_code != 200) {
          std::cerr << "API Error " << response.status_code << ": "
                    << response.text << " market_id=" << market_id
                    << " URL: " << url << '\n';
          return fetched_snapshots;
        }

        try {
          auto parsed_data =
              nlohmann::json::parse(response.text)
                  .get<PolyBacktestApiSchemas::SnapshotsResponse>();
          const auto snapshot_count = parsed_data.snapshots.size();

          if (snapshot_count == 0) {
            std::cout << "No snapshots found for market_id=" << market_id
                      << '\n';
            break;
          }

          std::cout << "Fetched " << snapshot_count
                    << " snapshots for market_id=" << market_id
                    << " offset=" << offset << '\n';

          fetched_snapshots.push_back(std::move(parsed_data));

          if (snapshot_count < limit) {
            break;
          }

          // For DBG, will need to be removed
          if (offset > 2000) {
            return fetched_snapshots;
          }

          offset += limit;

        } catch (const nlohmann::json::exception &e) {
          std::cerr << "JSON parse error for market_id=" << market_id << ": "
                    << e.what() << "\n";
          return fetched_snapshots;
        }
      }
    }
  }

  return fetched_snapshots;
}

std::vector<MarketEvent> fetch_polymarket_market_events_from_epochs(
    cpr::Session &session, std::string_view slug,
    const std::vector<uint64_t> &start_epochs, const EpochRange &fetch_range,
    const std::optional<std::string> &api_key) {
  const auto snapshot_pages = fetch_book_snapshot_data_from_epochs(
      session, slug, start_epochs, fetch_range, api_key);
  const auto grouped_snapshot_pages =
      group_snapshot_pages_by_condition_id(snapshot_pages);

  cpr::Session trade_session;
  build_header(trade_session, api_key);

  std::unordered_map<std::string, std::vector<PolymarketApiSchemas::Trade>>
      trades_by_condition;
  trades_by_condition.reserve(grouped_snapshot_pages.size());

  for (const auto &[condition_id, grouped_snapshot_page] :
       grouped_snapshot_pages) {
    (void)grouped_snapshot_page;
    const auto trades = fetch_trade_data_for_condition(trade_session, condition_id);
    trades_by_condition.emplace(
        condition_id, filter_trades_by_epoch_range(trades, fetch_range));
  }

  return build_polymarket_market_events(snapshot_pages, trades_by_condition);
}

} // namespace

namespace {

constexpr uint64_t SEVEN_DAY_WINDOW_SECONDS =
    std::chrono::duration_cast<std::chrono::seconds>(std::chrono::days{7})
        .count();

/// Group orderbook snapshot in groupd of conditions_id
std::unordered_map<std::string, PolyBacktestApiSchemas::SnapshotsResponse>
group_snapshot_pages_by_condition_id(
    const std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
        &snapshot_pages) {
  std::unordered_map<std::string, PolyBacktestApiSchemas::SnapshotsResponse>
      grouped_snapshot_pages;

  for (const auto &page : snapshot_pages) {
    auto [it, inserted] =
        grouped_snapshot_pages.try_emplace(page.market.condition_id);
    auto &grouped_page = it->second;

    if (inserted) {
      grouped_page.market = page.market;
      grouped_page.total = 0;
      grouped_page.limit = page.limit;
      grouped_page.offset = 0;
    }

    grouped_page.snapshots.insert(grouped_page.snapshots.end(),
                                  page.snapshots.begin(), page.snapshots.end());
    grouped_page.total += static_cast<uint32_t>(page.snapshots.size());
  }

  return grouped_snapshot_pages;
}

void sort_snapshot_page_by_time(
    PolyBacktestApiSchemas::SnapshotsResponse &page) {
  std::sort(
      page.snapshots.begin(), page.snapshots.end(),
      [](const auto &lhs, const auto &rhs) { return lhs.time < rhs.time; });
}

std::optional<uint64_t>
parse_optional_epoch_seconds(const std::optional<std::string> &time_str) {
  if (!time_str) {
    return std::nullopt;
  }

  return to_epoch_seconds(*time_str);
}

std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
fetch_windowed_snapshot_pages(std::string_view slug,
                              const EpochRange &epoch_range,
                              const std::optional<std::string> &api_key,
                              uint32_t interval_secs) {
  const auto windows =
      split_epoch_range_into_windows(epoch_range, SEVEN_DAY_WINDOW_SECONDS);

  if (windows.empty()) {
    return {};
  }

  const std::string slug_copy{slug};
  const std::optional<std::string> api_key_copy = api_key;
  std::vector<std::vector<PolyBacktestApiSchemas::SnapshotsResponse>>
      windowed_snapshot_pages(windows.size());
  std::vector<std::exception_ptr> worker_errors(windows.size());
  std::vector<std::thread> workers;
  workers.reserve(windows.size());

  for (std::size_t i = 0; i < windows.size(); ++i) {
    const auto window = windows[i];
    const uint64_t inclusive_end_seconds = window.end_seconds - 1;
    workers.emplace_back([&, i, window, slug_copy, api_key_copy, interval_secs,
                          inclusive_end_seconds]() {
      try {
        cpr::Session window_session;
        windowed_snapshot_pages[i] = fetch_book_snapshot_data(
            window_session, slug_copy, window.start_seconds,
            inclusive_end_seconds, api_key_copy, interval_secs);
      } catch (...) {
        worker_errors[i] = std::current_exception();
      }
    });
  }

  for (auto &worker : workers) {
    worker.join();
  }

  for (const auto &worker_error : worker_errors) {
    if (worker_error) {
      std::rethrow_exception(worker_error);
    }
  }

  std::vector<PolyBacktestApiSchemas::SnapshotsResponse> snapshot_pages;
  std::size_t total_pages = 0;
  for (const auto &pages : windowed_snapshot_pages) {
    total_pages += pages.size();
  }

  snapshot_pages.reserve(total_pages);
  for (auto &pages : windowed_snapshot_pages) {
    snapshot_pages.insert(snapshot_pages.end(),
                          std::make_move_iterator(pages.begin()),
                          std::make_move_iterator(pages.end()));
  }

  return snapshot_pages;
}

std::vector<MarketEvent> fetch_polymarket_market_events_windowed(
    std::string_view slug, const EpochRange &epoch_range,
    const std::optional<std::string> &api_key, uint32_t interval_secs) {
  const auto snapshot_pages =
      fetch_windowed_snapshot_pages(slug, epoch_range, api_key, interval_secs);
  const auto grouped_snapshot_pages =
      group_snapshot_pages_by_condition_id(snapshot_pages);

  cpr::Session trade_session;
  build_header(trade_session, api_key);

  std::unordered_map<std::string, std::vector<PolymarketApiSchemas::Trade>>
      trades_by_condition;
  trades_by_condition.reserve(grouped_snapshot_pages.size());

  for (const auto &[condition_id, grouped_snapshot_page] :
       grouped_snapshot_pages) {
    (void)grouped_snapshot_page;
    trades_by_condition.emplace(condition_id, fetch_trade_data_for_condition(
                                                  trade_session, condition_id));
  }

  return build_polymarket_market_events(snapshot_pages, trades_by_condition);
}

} // namespace

/// Build a vector of market events from combining snapshots data and trade data
std::vector<MarketEvent> build_polymarket_market_events(
    const std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
        &snapshot_pages,
    const std::unordered_map<std::string,
                             std::vector<PolymarketApiSchemas::Trade>>
        &trades_by_condition) {
  auto grouped_snapshot_pages =
      group_snapshot_pages_by_condition_id(snapshot_pages);
  std::vector<MarketEvent> all_market_events;

  for (auto &[condition_id, grouped_snapshot_page] : grouped_snapshot_pages) {
    sort_snapshot_page_by_time(grouped_snapshot_page);

    const auto trades_it = trades_by_condition.find(condition_id);
    const auto trades =
        trades_it == trades_by_condition.end()
            ? std::span<const PolymarketApiSchemas::Trade>{}
            : std::span<const PolymarketApiSchemas::Trade>{trades_it->second};

    auto condition_market_events =
        parse_polymarket_binary_orderbooks_depth(grouped_snapshot_page, trades);
    all_market_events.insert(
        all_market_events.end(),
        std::make_move_iterator(condition_market_events.begin()),
        std::make_move_iterator(condition_market_events.end()));
  }

  sort_market_events(all_market_events);
  return all_market_events;
}

std::vector<MarketEvent> merge_windowed_market_events(
    const std::vector<std::vector<MarketEvent>> &windowed_market_events) {
  std::vector<MarketEvent> merged_market_events;
  std::size_t total_events = 0;

  for (const auto &window_events : windowed_market_events) {
    total_events += window_events.size();
  }

  merged_market_events.reserve(total_events);
  for (const auto &window_events : windowed_market_events) {
    merged_market_events.insert(merged_market_events.end(),
                                window_events.begin(), window_events.end());
  }

  sort_market_events(merged_market_events);
  return merged_market_events;
}

std::vector<PolymarketApiSchemas::Trade> filter_trades_by_epoch_range(
    std::span<const PolymarketApiSchemas::Trade> trades,
    EpochRange epoch_range) {
  std::vector<PolymarketApiSchemas::Trade> filtered_trades;

  if (epoch_range.start_seconds >= epoch_range.end_seconds) {
    return filtered_trades;
  }

  const uint64_t start_ms = epoch_range.start_seconds * 1000U;
  const uint64_t end_ms = epoch_range.end_seconds * 1000U;

  filtered_trades.reserve(trades.size());
  for (const auto &trade : trades) {
    if (trade.timestamp >= start_ms && trade.timestamp < end_ms) {
      filtered_trades.push_back(trade);
    }
  }

  return filtered_trades;
}

std::vector<MarketEvent> fetch_polymarket_market_events(
    std::string_view slug, std::optional<std::string> start_time,
    std::optional<std::string> end_time, std::optional<std::string> api_key,
    uint32_t interval_secs) {
  const auto start_epoch_seconds = parse_optional_epoch_seconds(start_time);
  const auto end_epoch_seconds = parse_optional_epoch_seconds(end_time);
  const auto epoch_range =
      resolve_epoch_range(start_epoch_seconds, end_epoch_seconds);

  return fetch_polymarket_market_events_windowed(slug, epoch_range, api_key,
                                                 interval_secs);
}

std::vector<MarketEvent>
fetch_polymarket_market_events(cpr::Session &session, std::string_view slug,
                               std::optional<uint64_t> start_epoch_seconds,
                               std::optional<uint64_t> end_epoch_seconds,
                               std::optional<std::string> api_key,
                               uint32_t interval_secs) {
  /// Process snapshot
  const auto snapshot_pages =
      fetch_book_snapshot_data(session, slug, start_epoch_seconds,
                               end_epoch_seconds, api_key, interval_secs);

  auto grouped_snapshot_pages =
      group_snapshot_pages_by_condition_id(snapshot_pages);
  std::unordered_map<std::string, std::vector<PolymarketApiSchemas::Trade>>
      trades_by_condition;

  /// Process trades
  for (const auto &[condition_id, grouped_snapshot_page] :
       grouped_snapshot_pages) {
    (void)grouped_snapshot_page;
    trades_by_condition.emplace(
        condition_id, fetch_trade_data_for_condition(session, condition_id));
  }

  /// Combine snapshots and trades data
  return build_polymarket_market_events(snapshot_pages, trades_by_condition);
}

std::vector<MarketEvent> parse_polymarket_binary_orderbooks_depth(
    const PolyBacktestApiSchemas::SnapshotsResponse &snapshots) {
  return parse_polymarket_binary_orderbooks_depth(snapshots, {});
}

std::vector<MarketEvent> parse_polymarket_binary_orderbooks_depth(
    const PolyBacktestApiSchemas::SnapshotsResponse &snapshots,
    std::span<const PolymarketApiSchemas::Trade> trades) {
  std::vector<MarketEvent> market_events;
  process_polymarket_binary_orderbooks_trade(
      trades, [&market_events](const MarketEvent &event) {
        append_with_source_sequence(market_events, event);
      }, &snapshots.market);
  append_snapshot_events(market_events, snapshots);
  sort_market_events(market_events);

  return market_events;
}

std::vector<MarketEvent>
parse_trade(std::span<const PolymarketApiSchemas::Trade> trades) {
  std::vector<MarketEvent> market_events;
  process_polymarket_binary_orderbooks_trade(
      trades, [&market_events](const MarketEvent &event) {
        append_with_source_sequence(market_events, event);
      });

  return market_events;
}

constexpr int DEFAULT_MARKET_EVENTS_CAPACITY = 50000;

struct alignas(64) MarketEventBucket {
  std::atomic<std::uint64_t> events_written;
  uint64_t start_time_ms;
  uint64_t end_time_ms;
  char reserved[40];

  MarketEvent events[DEFAULT_MARKET_EVENTS_CAPACITY];
};

MarketEventBucket *create_mmap_bucket(const std::filesystem::path &file_path,
                                      std::uint64_t start_ms,
                                      std::uint64_t end_ms, int &out_fd) {
  std::filesystem::create_directories(file_path.parent_path());

  out_fd =
      open(file_path.c_str(), O_RDWR | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
  if (out_fd == -1) {
    std::cerr << "Failed to open file: " << file_path << "\n";
    return nullptr;
  }

  size_t required_size = sizeof(MarketEventBucket);

  if (ftruncate(out_fd, required_size) == -1) {
    std::cerr << "Failed to truncate file.\n";
    close(out_fd);
    return nullptr;
  }

  void *map_ptr = mmap(nullptr, required_size, PROT_READ | PROT_WRITE,
                       MAP_SHARED, out_fd, 0);
  if (map_ptr == MAP_FAILED) {
    std::cerr << "mmap failed.\n";
    close(out_fd);
    return nullptr;
  }

  MarketEventBucket *bucket = new (map_ptr) MarketEventBucket();

  bucket->events_written.store(0, std::memory_order_relaxed);
  bucket->start_time_ms = start_ms;
  bucket->end_time_ms = end_ms;

  std::cout << "Successfully mapped " << required_size << " bytes to "
            << file_path << "\n";
  return bucket;
}

namespace {

void write_worker_market_events(const std::filesystem::path &output_path,
                                std::string_view slug,
                                const WorkerFetchPlan &plan,
                                std::optional<std::string> api_key) {
  cpr::Session session;
  const auto market_events = fetch_polymarket_market_events_from_epochs(
      session, slug, plan.start_epochs, plan.fetch_range, api_key);

  int fd = -1;
  MarketEventBucket *market_event_bucket =
      create_mmap_bucket(output_path, plan.fetch_range.start_seconds * 1000U,
                         plan.fetch_range.end_seconds * 1000U, fd);
  if (!market_event_bucket) {
    throw std::runtime_error("Failed to create mmap bucket for " +
                             output_path.string());
  }

  std::uint64_t current_index = 0;
  for (const auto &event : market_events) {
    if (current_index >= DEFAULT_MARKET_EVENTS_CAPACITY) {
      std::cerr << "CRITICAL: Market Event Bucket overflowed" << std::endl;
      break;
    }

    MarketEvent &slot = market_event_bucket->events[current_index];
    copy_market_event(slot, event);
    ++current_index;
  }

  market_event_bucket->events_written.store(current_index,
                                            std::memory_order_release);

  std::cout << "wrote " << current_index << " events to " << output_path
            << '\n';

  munmap(market_event_bucket, sizeof(MarketEventBucket));
  close(fd);
}

} // namespace

std::vector<std::filesystem::path>
spawn_workers(std::string_view slug, std::optional<std::string> start_time,
              std::optional<std::string> end_time,
              std::optional<uint32_t> num_of_threads,
              std::optional<std::string> api_key, uint32_t interval_secs) {
  const uint32_t worker_count =
      num_of_threads.value_or(DEFAULT_WORKER_THREADS_NUM);
  if (worker_count == 0U) {
    throw std::invalid_argument("spawn_workers requires at least one worker");
  }

  const auto start_epoch_seconds = parse_optional_epoch_seconds(start_time);
  const auto end_epoch_seconds = parse_optional_epoch_seconds(end_time);
  const auto epoch_range =
      resolve_epoch_range(start_epoch_seconds, end_epoch_seconds);
  const auto start_epochs = get_start_epochs_of_interval(
      epoch_range.start_seconds, epoch_range.end_seconds, interval_secs);
  const auto data_dir = std::filesystem::current_path() / "backdata";
  const auto worker_plans = plan_worker_fetches(
      slug, start_epochs, epoch_range, worker_count, interval_secs, data_dir);

  std::vector<std::jthread> workers;
  std::vector<std::exception_ptr> errors(worker_plans.size());
  workers.reserve(worker_plans.size());
  for (std::size_t i = 0; i < worker_plans.size(); ++i) {
    const auto plan = worker_plans[i];
    workers.emplace_back(
        [&, i, plan, api_key](std::stop_token) {
          try {
            write_worker_market_events(plan.output_path, slug, plan, api_key);
          } catch (...) {
            errors[i] = std::current_exception();
          }
        });
  }

  for (auto &worker : workers) {
    if (worker.joinable()) {
      worker.join();
    }
  }

  for (const auto &error : errors) {
    if (error) {
      std::rethrow_exception(error);
    }
  }

  std::vector<std::filesystem::path> output_paths;
  output_paths.reserve(worker_plans.size());
  for (const auto &plan : worker_plans) {
    output_paths.push_back(plan.output_path);
  }

  return output_paths;
}
