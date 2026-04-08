#include "engines/polymarket/exec/execution.hpp"
#include "engines/polymarket/feed/feed.hpp"
#include "engines/fx/exec/execution.hpp"
#include "strategies/fx/strategy.hpp"
#include "strategies/polymarket/strategy.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>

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

void print_result(const EngineTypes::BacktestResult &result) {
  std::cout << "slug=" << result.slug << '\n';
  std::cout << "outcome=" << result.outcome << '\n';
  std::cout << "orders_submitted=" << result.orders_submitted << '\n';
  std::cout << "orders_filled=" << result.orders_filled << '\n';
  std::cout << "num_trades=" << result.num_trades << '\n';
  std::cout << "total_pnl=" << result.total_pnl << '\n';
  std::cout << "net_pnl=" << result._net_pnl << '\n';
}

} // namespace

int main() {
  try {
    const fx::RuntimeMode mode = fx::read_runtime_mode_from_env();
    const std::filesystem::path cache_root =
        read_env_string("KARO_BACKTEST_CACHE_ROOT")
            .value_or((std::filesystem::current_path() / ".karo-backtest-cache")
                          .string());

    if (mode == fx::RuntimeMode::FxCandles) {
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
        .interval_secs = 900U, //15m market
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
    print_result(result);
    return 0;
  } catch (const std::exception &ex) {
    std::cerr << "backtest failed: " << ex.what() << '\n';
    return 1;
  }
}
