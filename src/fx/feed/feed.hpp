#pragma once

#include "fx/data/loader.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fx {

struct FxFeedRequest {
  std::string symbol;
  std::string timeframe;
  std::optional<std::uint64_t> start_datetime = std::nullopt;
  std::optional<std::uint64_t> end_datetime = std::nullopt;
};

std::filesystem::path resolve_fx_csv_path(const std::filesystem::path &cache_root,
                                          const FxFeedRequest &request);

class FxFeedSession {
public:
  FxFeedSession() = default;
  explicit FxFeedSession(std::vector<FxBar> bars);

  std::span<const FxBar> bars() const;

private:
  std::vector<FxBar> bars_;
};

class FxFeed {
public:
  explicit FxFeed(std::filesystem::path cache_root);

  FxFeedSession open(const FxFeedRequest &request) const;

private:
  std::filesystem::path cache_root_;
};

} // namespace fx
