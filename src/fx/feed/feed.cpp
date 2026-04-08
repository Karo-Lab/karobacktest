#include "fx/feed/feed.hpp"

#include <algorithm>

namespace fx {

std::filesystem::path resolve_fx_csv_path(const std::filesystem::path &cache_root,
                                          std::string_view symbol,
                                          std::string_view timeframe) {
  return cache_root / "forex" / std::string(symbol) /
         (std::string(timeframe) + ".csv");
}

FxFeedSession::FxFeedSession() = default;

FxFeedSession::FxFeedSession(std::vector<FxBar> bars) : bars_(std::move(bars)) {}

std::span<const FxBar> FxFeedSession::bars() const { return bars_; }

FxFeed::FxFeed(std::filesystem::path cache_root)
    : cache_root_(std::move(cache_root)) {}

FxFeedSession FxFeed::open(const FxFeedRequest &request) const {
  auto bars =
      load_fx_bars(resolve_fx_csv_path(cache_root_, request.symbol, request.timeframe));

  if (request.start_time || request.end_time) {
    std::vector<FxBar> filtered;
    filtered.reserve(bars.size());
    for (const auto &bar : bars) {
      if (request.start_time && bar.datetime < *request.start_time) {
        continue;
      }
      if (request.end_time && bar.datetime > *request.end_time) {
        continue;
      }
      filtered.push_back(bar);
    }
    bars = std::move(filtered);
  }

  return FxFeedSession(std::move(bars));
}

} // namespace fx
