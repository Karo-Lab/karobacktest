#include "app/runtime.hpp"
#include "engines/fx/exec/execution.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

namespace {

class EnvVarGuard {
public:
  EnvVarGuard(const char *name, std::optional<std::string> value)
      : name_(name) {
    if (const char *existing = std::getenv(name_)) {
      had_original_ = true;
      original_ = existing;
    }

    if (value) {
      ::setenv(name_, value->c_str(), 1);
    } else {
      ::unsetenv(name_);
    }
  }

  ~EnvVarGuard() {
    if (had_original_) {
      ::setenv(name_, original_.c_str(), 1);
    } else {
      ::unsetenv(name_);
    }
  }

private:
  const char *name_;
  bool had_original_ = false;
  std::string original_;
};

struct TempDir {
  std::filesystem::path path;

  explicit TempDir(std::string_view prefix) {
    static std::uint64_t counter = 0U;
    path = std::filesystem::temp_directory_path() /
           (std::string(prefix) + "-" + std::to_string(counter++));
    std::filesystem::create_directories(path);
  }

  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

void copy_fixture_to_cache_root(const std::filesystem::path &cache_root) {
  const auto fixture = std::filesystem::path(__FILE__).parent_path() /
                       "fixtures" / "EURUSD_M1.csv";
  const auto dest = cache_root / "forex" / "EURUSD" / "M1.csv";
  std::filesystem::create_directories(dest.parent_path());
  std::filesystem::copy_file(fixture, dest,
                             std::filesystem::copy_options::overwrite_existing);
}

void test_mode_parsing_defaults_to_polymarket() {
  EnvVarGuard mode_guard("KARO_BACKTEST_MODE", std::nullopt);

  assert(app::read_runtime_mode_from_env() ==
         app::RuntimeMode::PolymarketHft);
  assert(app::parse_runtime_mode("fx_candles") ==
         app::RuntimeMode::FxCandles);
  assert(app::parse_runtime_mode("polymarket_hft") ==
         app::RuntimeMode::PolymarketHft);
}

void test_fx_config_resolves_cache_root_symbol_and_timeframe() {
  const auto temp_root =
      std::filesystem::temp_directory_path() / "karo-fx-execution-config";
  std::filesystem::create_directories(temp_root);

  EnvVarGuard mode_guard("KARO_BACKTEST_MODE", std::string("fx_candles"));
  EnvVarGuard root_guard("KARO_BACKTEST_CACHE_ROOT", temp_root.string());
  EnvVarGuard symbol_guard("KARO_BACKTEST_FX_SYMBOL", std::string("EURUSD"));
  EnvVarGuard timeframe_guard("KARO_BACKTEST_FX_TIMEFRAME", std::string("M1"));
  EnvVarGuard start_guard("KARO_BACKTEST_FX_START_SECONDS",
                          std::string("1000"));
  EnvVarGuard end_guard("KARO_BACKTEST_FX_END_SECONDS", std::string("2000"));
  EnvVarGuard cash_guard("KARO_BACKTEST_FX_INITIAL_CASH",
                         std::string("1234.5"));

  const auto config = fx::read_fx_execution_config_from_env();

  assert(config.cache_root == temp_root);
  assert(config.symbol == "EURUSD");
  assert(config.timeframe == "M1");
  assert(config.start_time.has_value());
  assert(*config.start_time == 1000U);
  assert(config.end_time.has_value());
  assert(*config.end_time == 2000U);
  assert(std::abs(config.initial_cash - 1234.5) < 1e-9);
}

void test_polymarket_mode_still_defaults_when_unset() {
  EnvVarGuard mode_guard("KARO_BACKTEST_MODE", std::nullopt);

  assert(app::read_runtime_mode_from_env() ==
         app::RuntimeMode::PolymarketHft);
}

void test_fx_result_format_omits_binary_outcome_semantics() {
  const fx::FxBacktestResult result{
      .symbol = "EURUSD",
      .timeframe = "M1",
      .total_pnl = 0.04,
      .realized_pnl = 0.0,
      .unrealized_pnl = 0.04,
      .total_fees = 0.0,
      .num_fills = 1U,
      .start_ts = 1000U,
      .end_ts = 3000U,
  };

  const auto text = fx::format_fx_result(result);

  assert(text.find("symbol=EURUSD") != std::string::npos);
  assert(text.find("timeframe=M1") != std::string::npos);
  assert(text.find("outcome=") == std::string::npos);
  assert(text.find("total_pnl=0.04") != std::string::npos);
  assert(text.find("num_fills=1") != std::string::npos);
}

void test_fx_executor_runs_end_to_end_from_local_fixture() {
  TempDir cache_root("fx-execution-fixture");
  copy_fixture_to_cache_root(cache_root.path);

  const fx::FxExecutionConfig config{
      .cache_root = cache_root.path,
      .symbol = "EURUSD",
      .timeframe = "M1",
      .initial_cash = 1000.0,
  };

  fx::FxBacktestExecutor executor;
  fx::SingleShotFxStrategy strategy{"EURUSD", 1.0};

  const auto result = executor.execute(config, strategy);
  const auto &state = executor.accountant().state();

  assert(result.symbol == "EURUSD");
  assert(result.timeframe == "M1");
  assert(result.num_fills == 1U);
  assert(std::abs(state.position.quantity - 1.0) < 1e-9);
  assert(std::abs(state.position.avg_price - 1.20) < 1e-9);
  assert(std::abs(result.realized_pnl) < 1e-9);
  assert(std::abs(result.unrealized_pnl - 0.04) < 1e-9);
  assert(std::abs(result.total_pnl - 0.04) < 1e-9);
  assert(std::abs(state.equity - 1000.04) < 1e-9);
}

} // namespace

int main() {
  test_mode_parsing_defaults_to_polymarket();
  test_fx_config_resolves_cache_root_symbol_and_timeframe();
  test_polymarket_mode_still_defaults_when_unset();
  test_fx_result_format_omits_binary_outcome_semantics();
  test_fx_executor_runs_end_to_end_from_local_fixture();
  return 0;
}
