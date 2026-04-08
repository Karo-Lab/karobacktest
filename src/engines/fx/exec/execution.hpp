#pragma once

#include "engines/fx/engine/accountant.hpp"
#include "engines/fx/engine/simulator.hpp"
#include "engines/fx/feed/feed.hpp"
#include "strategies/fx/strategy.hpp"

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>

namespace fx {

enum class RuntimeMode { PolymarketHft, FxCandles };

RuntimeMode parse_runtime_mode(std::string_view value);
RuntimeMode read_runtime_mode_from_env();
std::string_view runtime_mode_name(RuntimeMode mode);

struct FxExecutionConfig {
  std::filesystem::path cache_root;
  std::string symbol;
  std::string timeframe;
  std::optional<std::uint64_t> start_time = std::nullopt;
  std::optional<std::uint64_t> end_time = std::nullopt;
  double initial_cash = 1000.0;
};

FxExecutionConfig read_fx_execution_config_from_env();

std::string format_fx_result(const FxBacktestResult &result);
void print_fx_result(std::ostream &out, const FxBacktestResult &result);

class FxBacktestExecutor {
public:
  FxBacktestExecutor() = default;

  FxBacktestResult execute(const FxExecutionConfig &config,
                           IFxStrategy &strategy);

  const FxAccountant &accountant() const;

private:
  FxSimulator simulator_;
};

} // namespace fx
