#include "engines/fx/exec/execution.hpp"

#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace fx {
namespace {

std::optional<std::string> read_env_string(const char *name) {
  if (const char *value = std::getenv(name)) {
    if (*value != '\0') {
      return std::string(value);
    }
  }
  return std::nullopt;
}

std::optional<std::uint64_t> read_env_u64(const char *name) {
  if (const char *value = std::getenv(name)) {
    if (*value != '\0') {
      return static_cast<std::uint64_t>(std::stoull(value));
    }
  }
  return std::nullopt;
}

std::optional<double> read_env_double(const char *name) {
  if (const char *value = std::getenv(name)) {
    if (*value != '\0') {
      return std::stod(value);
    }
  }
  return std::nullopt;
}

} // namespace

RuntimeMode parse_runtime_mode(std::string_view value) {
  if (value == "fx_candles") {
    return RuntimeMode::FxCandles;
  }
  if (value == "polymarket_hft" || value == "polymarket") {
    return RuntimeMode::PolymarketHft;
  }

  throw std::invalid_argument("unsupported KARO_BACKTEST_MODE: " +
                              std::string(value));
}

RuntimeMode read_runtime_mode_from_env() {
  const auto value = read_env_string("KARO_BACKTEST_MODE");
  if (!value) {
    return RuntimeMode::PolymarketHft;
  }

  return parse_runtime_mode(*value);
}

std::string_view runtime_mode_name(RuntimeMode mode) {
  switch (mode) {
  case RuntimeMode::PolymarketHft:
    return "polymarket_hft";
  case RuntimeMode::FxCandles:
    return "fx_candles";
  }

  return "polymarket_hft";
}

FxExecutionConfig read_fx_execution_config_from_env() {
  FxExecutionConfig config;
  config.cache_root =
      read_env_string("KARO_BACKTEST_CACHE_ROOT")
          .value_or((std::filesystem::current_path() / ".karo-backtest-cache")
                        .string());
  config.symbol = read_env_string("KARO_BACKTEST_FX_SYMBOL").value_or("EURUSD");
  config.timeframe =
      read_env_string("KARO_BACKTEST_FX_TIMEFRAME").value_or("M1");
  config.start_time = read_env_u64("KARO_BACKTEST_FX_START_SECONDS");
  config.end_time = read_env_u64("KARO_BACKTEST_FX_END_SECONDS");
  config.initial_cash =
      read_env_double("KARO_BACKTEST_FX_INITIAL_CASH").value_or(1000.0);
  return config;
}

std::string format_fx_result(const FxBacktestResult &result) {
  std::ostringstream oss;
  oss << "symbol=" << result.symbol << '\n';
  oss << "timeframe=" << result.timeframe << '\n';
  oss << "start_ts=" << result.start_ts << '\n';
  oss << "end_ts=" << result.end_ts << '\n';
  oss << "num_fills=" << result.num_fills << '\n';
  oss << "realized_pnl=" << result.realized_pnl << '\n';
  oss << "unrealized_pnl=" << result.unrealized_pnl << '\n';
  oss << "total_pnl=" << result.total_pnl << '\n';
  oss << "total_fees=" << result.total_fees << '\n';
  return oss.str();
}

void print_fx_result(std::ostream &out, const FxBacktestResult &result) {
  out << format_fx_result(result);
}

FxBacktestResult FxBacktestExecutor::execute(const FxExecutionConfig &config,
                                             IFxStrategy &strategy) {
  FxFeed feed(config.cache_root);
  FxFeedRequest request{
      .symbol = config.symbol,
      .timeframe = config.timeframe,
      .start_time = config.start_time,
      .end_time = config.end_time,
  };

  const auto session = feed.open(request);
  return simulator_.run(config.symbol, config.timeframe, session.bars(),
                        strategy, config.initial_cash);
}

const FxAccountant &FxBacktestExecutor::accountant() const {
  return simulator_.accountant();
}

} // namespace fx
