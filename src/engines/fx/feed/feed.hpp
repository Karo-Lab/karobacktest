#pragma once

#include "engines/fx/data/loader.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fx {

struct FxFeedRequest {
  std::string symbol;
  std::string timeframe;
  std::optional<std::uint64_t> start_time = std::nullopt;
  std::optional<std::uint64_t> end_time = std::nullopt;
};

std::filesystem::path resolve_fx_csv_path(const std::filesystem::path &cache_root,
                                          std::string_view symbol,
                                          std::string_view timeframe);

class FxFeedSession {
public:
  FxFeedSession();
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
