#include "engines/fx/feed/feed.hpp"

#include <algorithm>
#include <stdexcept>

namespace fx {

namespace {

bool is_safe_path_component(std::string_view component) {
  if (component.empty() || component == "." || component == "..") {
    return false;
  }

  return component.find_first_of("/\\") == std::string_view::npos;
}

void validate_path_component(std::string_view component,
                             std::string_view field_name) {
  if (!is_safe_path_component(component)) {
    throw std::invalid_argument("invalid FX cache " + std::string(field_name) +
                                ": " + std::string(component));
  }
}

} // namespace

std::filesystem::path resolve_fx_csv_path(const std::filesystem::path &cache_root,
                                          std::string_view symbol,
                                          std::string_view timeframe) {
  validate_path_component(symbol, "symbol");
  validate_path_component(timeframe, "timeframe");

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
