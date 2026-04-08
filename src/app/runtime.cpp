#include "app/runtime.hpp"

#include "app/result_print.hpp"
#include "engines/fx/exec/execution.hpp"
#include "engines/polymarket/exec/execution.hpp"
#include "engines/polymarket/feed/feed.hpp"
#include "strategies/fx/strategy.hpp"
#include "strategies/polymarket/strategy.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>

namespace app {
namespace {

std::optional<std::string> read_env_string(const char *name) {
  if (const char *value = std::getenv(name)) {
    if (*value != '\0') {
      return std::string(value);
    }
  }
  return std::nullopt;
}

std::uint64_t read_env_u64(const char *name, std::uint64_t fallback) {
  if (const char *value = std::getenv(name)) {
    if (*value != '\0') {
      return static_cast<std::uint64_t>(std::stoull(value));
    }
  }
  return fallback;
}

RuntimeMode parse_runtime_mode_impl(std::string_view value) {
  if (value == "fx_candles") {
    return RuntimeMode::FxCandles;
  }
  if (value == "polymarket_hft" || value == "polymarket") {
    return RuntimeMode::PolymarketHft;
  }

  throw std::invalid_argument("unsupported KARO_BACKTEST_MODE: " +
                              std::string(value));
}

int run_impl() {
  const RuntimeMode mode = read_runtime_mode_from_env();
  const std::filesystem::path cache_root =
      read_env_string("KARO_BACKTEST_CACHE_ROOT")
          .value_or((std::filesystem::current_path() / ".karo-backtest-cache")
                        .string());

  if (mode == RuntimeMode::FxCandles) {
    const auto fx_config = fx::read_fx_execution_config_from_env();
    fx::FxBacktestExecutor executor;
    fx::SingleShotFxStrategy strategy{fx_config.symbol, 1.0};
    const auto result = executor.execute(fx_config, strategy);
    fx::print_fx_result(std::cout, result);
    return 0;
  }

  const std::string slug =
      read_env_string("KARO_BACKTEST_SLUG").value_or("btc-updown-15m");
  const std::uint64_t start_seconds =
      read_env_u64("KARO_BACKTEST_START_SECONDS", 1774803600ULL);
  const std::uint64_t end_seconds =
      read_env_u64("KARO_BACKTEST_END_SECONDS", 1775226358ULL);
  const std::optional<std::string> api_key =
      read_env_string("KARO_BACKTEST_API_KEY");
  const std::int8_t win_outcome =
      read_env_string("KARO_BACKTEST_OUTCOME").value_or("UP") == "DOWN"
          ? DOWN_TOKEN
          : UP_TOKEN;

  feed::BacktestFeed feed(cache_root);
  feed::FeedRequest request{
      .slug = slug,
      .epoch_range = {.start_seconds = start_seconds,
                      .end_seconds = end_seconds},
      .api_key = api_key,
      .interval_secs = 900U,
  };

  auto session = feed.open(request);

  BacktestExecutor executor(ExecutorConfig{
      .initial_capital = 1000.0f,
      .taker_fee = 0.0f,
      .maker_fee = 0.0f,
      .maker_rebate = 0.0f,
      .queue_model_type = QueueModelType::POWER3,
  },
                            std::make_unique<SingleShotStrategy>());

  const auto result = executor.execute(slug, session, win_outcome);
  print_polymarket_result(std::cout, result);
  return 0;
}

} // namespace

RuntimeMode parse_runtime_mode(std::string_view value) {
  return parse_runtime_mode_impl(value);
}

RuntimeMode read_runtime_mode_from_env() {
  const auto value = read_env_string("KARO_BACKTEST_MODE");
  if (!value) {
    return RuntimeMode::PolymarketHft;
  }

  return parse_runtime_mode_impl(*value);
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

int run_from_env() {
  try {
    return run_impl();
  } catch (const std::exception &ex) {
    std::cerr << "backtest failed: " << ex.what() << '\n';
    return 1;
  }
}

} // namespace app
