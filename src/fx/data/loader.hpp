#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace fx {

struct FxBar {
  std::uint64_t datetime = 0U;
  double open = 0.0;
  double high = 0.0;
  double low = 0.0;
  double close = 0.0;
  double volume = 0.0;
};

std::vector<FxBar> load_fx_bars(const std::filesystem::path &path);

} // namespace fx
