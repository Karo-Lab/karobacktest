#include "fx/feed/feed.hpp"

#include <algorithm>
#include <utility>

namespace fx {
namespace {

std::vector<FxBar> filter_bars(const std::vector<FxBar> &bars,
                               const FxFeedRequest &request) {
  std::vector<FxBar> filtered;
  filtered.reserve(bars.size());

  for (const auto &bar : bars) {
    if (request.start_datetime && bar.datetime < *request.start_datetime) {
      continue;
    }
    if (request.end_datetime && bar.datetime > *request.end_datetime) {
      continue;
    }

    filtered.push_back(bar);
  }

  return filtered;
}

} // namespace

std::filesystem::path resolve_fx_csv_path(const std::filesystem::path &cache_root,
                                          const FxFeedRequest &request) {
  return cache_root / "forex" / request.symbol / (request.timeframe + ".csv");
}

FxFeedSession::FxFeedSession(std::vector<FxBar> bars) : bars_(std::move(bars)) {}

std::span<const FxBar> FxFeedSession::bars() const { return bars_; }

FxFeed::FxFeed(std::filesystem::path cache_root)
    : cache_root_(std::move(cache_root)) {}

FxFeedSession FxFeed::open(const FxFeedRequest &request) const {
  const auto path = resolve_fx_csv_path(cache_root_, request);
  const auto bars = load_fx_bars(path);
  return FxFeedSession(filter_bars(bars, request));
}

} // namespace fx
