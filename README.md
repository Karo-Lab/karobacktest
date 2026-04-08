# karo_backtest

`karo_backtest` is a C++20 backtesting sandbox for Polymarket-style binary markets and offline Forex `1m` candles. It fetches historical market data, normalizes it into local memory-mapped artifacts, replays those artifacts through a simulator, and runs a strategy against the replayed order flow.

The default executable wires together:

- a historical feed with on-disk caching
- a simulation engine with queue-position and fill modeling
- a pluggable strategy interface
- a simple built-in `SingleShotStrategy`
- a separate FX candle engine with conservative next-bar fills

## What Is In The Repo

Key source areas:

- `src/data`: loaders, timestamp helpers, and market-event conversion utilities
- `src/feed`: cached feed sessions backed by event and depth artifacts
- `src/engine`: simulator, matching, accounting, latency, and queue models
- `src/exec`: top-level executor that resets state and produces `BacktestResult`
- `src/fx`: FX candle data loading, feed, accounting, strategy, simulator, and runtime execution
- `src/strategy`: strategy interface plus the built-in single-shot example
- `tools`: small utilities for inspecting bucket files and type sizes
- `tests`: coverage for loader/feed/simulator/execution/utilities

## Build

Requirements:

- CMake 3.20+
- a C++20 compiler
- `cpr`
- `nlohmann_json`

The project uses `find_package(cpr CONFIG REQUIRED)` and `find_package(nlohmann_json CONFIG REQUIRED)`, so those libraries need to be installed and discoverable by CMake before configuration.

Configure and build:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

`Debug` builds enable AddressSanitizer and UndefinedBehaviorSanitizer in `CMakeLists.txt`.

Useful targets include:

- `karo_backtest`
- `dump_market_event_bucket`
- `size_calculator`
- `feed_tests`
- `loader_tests`
- `fx_feed_tests`
- `fx_loader_tests`
- `fx_accountant_tests`
- `fx_execution_tests`
- `fx_simulator_tests`
- `fx_strategy_tests`
- `simulator_tests`
- `execution_factory_test`
- `execution_tests`

## Run The Main Backtest Binary

Build the binary, then run:

```bash
./build/karo_backtest
```

Runtime configuration is read from environment variables:

- `KARO_BACKTEST_MODE`: runtime mode, `polymarket_hft` by default or `fx_candles`
- `KARO_BACKTEST_CACHE_ROOT`: cache directory, default `./.karo-backtest-cache`
- `KARO_BACKTEST_SLUG`: market slug, default `btc-updown-15m`
- `KARO_BACKTEST_START_SECONDS`: start of replay window, default `1711929600`
- `KARO_BACKTEST_END_SECONDS`: end of replay window, default `1712016000`
- `KARO_BACKTEST_API_KEY`: optional API key for data fetching
- `KARO_BACKTEST_OUTCOME`: settlement outcome, `UP` or `DOWN`, default `UP`

FX mode uses local files under:

```text
./.karo-backtest-cache/forex/<symbol>/<timeframe>.csv
```

Additional FX variables:

- `KARO_BACKTEST_FX_SYMBOL`: FX pair symbol, default `EURUSD`
- `KARO_BACKTEST_FX_TIMEFRAME`: candle timeframe, default `M1`
- `KARO_BACKTEST_FX_START_SECONDS`: optional inclusive filter start
- `KARO_BACKTEST_FX_END_SECONDS`: optional inclusive filter end
- `KARO_BACKTEST_FX_INITIAL_CASH`: initial equity, default `1000`

Example:

```bash
KARO_BACKTEST_MODE=fx_candles \
KARO_BACKTEST_FX_SYMBOL=EURUSD \
KARO_BACKTEST_FX_TIMEFRAME=M1 \
./build/karo_backtest
```

The program prints a compact result summary. Polymarket mode keeps the existing binary-market output, while FX mode prints:

```text
symbol=...
timeframe=...
start_ts=...
end_ts=...
num_fills=...
realized_pnl=...
unrealized_pnl=...
total_pnl=...
total_fees=...
```

## Strategy And Execution Model

Strategies implement `IStrategy` in `src/strategy/strategy.hpp` and receive:

- `on_event(...)` for event batches plus mutable market state
- `on_fill(...)` when fills are delivered back to the strategy
- `on_order_update(...)` for order lifecycle updates
- `reset()` before a fresh execution

The built-in `SingleShotStrategy` submits one bid on the first matching ask-side depth snapshot for its configured token, then stays inactive until reset.

`BacktestExecutor` in `src/exec/execution.hpp` owns:

- executor configuration
- the selected strategy
- a reusable `Simulator`

Queue modeling is selected via `QueueModelType`. Current options are:

- `RISK_ADVERSE`
- `POWER`
- `POWER2`
- `POWER3`
- `LOG`
- `LOG2`

## Feed And Cache Artifacts

`BacktestFeed` produces a `BacktestFeedSession` backed by two artifact files:

- an event artifact containing normalized `MarketEvent` rows
- a depth artifact containing snapshot references and level arrays

The feed layer memory-maps those files for replay. If cached artifacts are missing or have an unsupported version, the feed rebuilds them.

## Test Suite

After building, run all registered tests with:

```bash
ctest --test-dir build --output-on-failure
```

The current CTest suite contains the original Polymarket executables plus the new FX suite:

- `feed_tests`
- `loader_tests`
- `spsc_test`
- `mpsc_tests`
- `mmap_tests`
- `types_header_self_contained_test`
- `matching_header_self_contained_test`
- `simulator_tests`
- `execution_factory_test`
- `execution_tests`
- `fx_feed_tests`
- `fx_loader_tests`
- `fx_accountant_tests`
- `fx_execution_tests`
- `fx_simulator_tests`
- `fx_strategy_tests`

You can also run a single executable directly from `build/`.

## Utility Binaries

`dump_market_event_bucket` reads a mapped market-event bucket file and writes a human-readable view next to it. Use `--json` for JSON output.

```bash
./build/dump_market_event_bucket path/to/bucket.bin
./build/dump_market_event_bucket --json path/to/bucket.bin
```

`size_calculator` prints the size and alignment of `MarketEvent`.
