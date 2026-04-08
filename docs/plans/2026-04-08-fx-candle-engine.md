# FX Candle Engine Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Add an offline Forex `1m` candle backtest mode that reads local CSV files from `.karo-backtest-cache/forex/` and runs through a dedicated FX bar-based engine without changing Polymarket HFT behavior.

**Architecture:** Keep the current Polymarket feed, engine, executor, and strategy stack intact. Add a sibling FX stack for CSV loading, bar replay, conservative next-bar execution, and mark-to-market accounting. Share only the outer runtime shell that selects the mode, resolves config, and prints results.

**Tech Stack:** C++20, `std::filesystem`, `std::chrono`, `std::optional`, `std::vector`, existing CMake/CTest layout, local CSV parsing with standard library helpers

---

### Task 1: Lock down the FX CSV contract with focused loader tests

**Files:**
- Create: `tests/fx/fx_loader_tests.cpp`
- Create: `src/fx/data/loader.hpp`
- Create: `src/fx/data/loader.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Add tests that prove:
- CSV headers must exactly include `datetime,open,high,low,close,volume`
- numeric columns reject invalid values
- rows are parsed into chronological bar records
- invalid or missing files produce clear failures

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_loader_tests && ctest --test-dir build -R fx_loader_tests --output-on-failure`
Expected: FAIL because the FX loader and test target do not exist yet.

**Step 3: Write minimal implementation**

Implement:
- `FxBar` type
- CSV header validation
- row parsing helpers
- timestamp parsing for the expected `datetime` column
- a loader that returns `std::vector<FxBar>`

Keep this task limited to data loading only.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_loader_tests && ctest --test-dir build -R fx_loader_tests --output-on-failure`
Expected: PASS.

### Task 2: Add a local FX feed session over `.karo-backtest-cache/forex/`

**Files:**
- Create: `tests/fx/fx_feed_tests.cpp`
- Create: `src/fx/feed/feed.hpp`
- Create: `src/fx/feed/feed.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Add feed tests that prove:
- symbol/timeframe resolve to `.karo-backtest-cache/forex/<symbol>/<timeframe>.csv`
- the feed opens local predownloaded files without any network dependency
- optional start/end time filters trim the returned bar window correctly
- missing files fail with a clear message

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_feed_tests && ctest --test-dir build -R fx_feed_tests --output-on-failure`
Expected: FAIL because the FX feed layer does not exist yet.

**Step 3: Write minimal implementation**

Implement:
- `FxFeedRequest`
- `FxFeedSession`
- deterministic local-path resolution
- optional bar-range filtering
- a small `FxFeed` wrapper that loads bars through the FX loader

Do not add caching artifacts beyond direct file loading for v1.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_feed_tests && ctest --test-dir build -R fx_feed_tests --output-on-failure`
Expected: PASS.

### Task 3: Define the FX engine types and result model

**Files:**
- Create: `tests/fx/fx_types_header_self_contained_test.cpp`
- Create: `src/fx/types/types.hpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Add a self-contained header test that includes the new FX types and instantiates:
- bar type
- order type
- position type
- market state type
- result type

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_types_header_self_contained_test && ctest --test-dir build -R fx_types_header_self_contained_test --output-on-failure`
Expected: FAIL because the FX types do not exist yet.

**Step 3: Write minimal implementation**

Define types for:
- `FxBar`
- `FxOrder`
- `FxFill`
- `FxPosition`
- `FxMarketState`
- `FxBacktestResult`

These must be FX-specific and must not depend on `UP_TOKEN`, `DOWN_TOKEN`, or settlement fields.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_types_header_self_contained_test && ctest --test-dir build -R fx_types_header_self_contained_test --output-on-failure`
Expected: PASS.

### Task 4: Build the FX accountant with mark-to-market PnL

**Files:**
- Create: `tests/fx/fx_accountant_tests.cpp`
- Create: `src/fx/engine/accountant.hpp`
- Create: `src/fx/engine/accountant.cpp`
- Create: `src/fx/types/types.hpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Add tests that prove:
- long fills reduce cash and increase position
- short fills increase cash and create short exposure
- closing trades realize PnL correctly
- unrealized PnL is based on latest close
- equity and fees are reported correctly

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_accountant_tests && ctest --test-dir build -R fx_accountant_tests --output-on-failure`
Expected: FAIL because the FX accountant does not exist yet.

**Step 3: Write minimal implementation**

Implement:
- position tracking
- realized PnL
- unrealized PnL
- equity calculation
- fee accumulation
- snapshot stats required for results

Keep this accountant independent from the current Polymarket accountant.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_accountant_tests && ctest --test-dir build -R fx_accountant_tests --output-on-failure`
Expected: PASS.

### Task 5: Define the FX strategy contract and a proving strategy

**Files:**
- Create: `tests/fx/fx_strategy_tests.cpp`
- Create: `src/fx/strategy/strategy.hpp`
- Create: `src/fx/strategy/strategy.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Add tests that prove:
- FX strategies receive a closed bar and mutable FX market state
- strategies can emit market and limit orders
- the proving strategy submits one deterministic order and then stops

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_strategy_tests && ctest --test-dir build -R fx_strategy_tests --output-on-failure`
Expected: FAIL because the FX strategy interface does not exist yet.

**Step 3: Write minimal implementation**

Implement:
- `IFxStrategy`
- one intentionally simple proving strategy for integration tests

Keep the API bar-oriented. Do not force reuse of the Polymarket event strategy interface.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_strategy_tests && ctest --test-dir build -R fx_strategy_tests --output-on-failure`
Expected: PASS.

### Task 6: Implement conservative next-bar execution in the FX simulator

**Files:**
- Create: `tests/fx/fx_simulator_tests.cpp`
- Create: `src/fx/engine/simulator.hpp`
- Create: `src/fx/engine/simulator.cpp`
- Modify: `src/fx/engine/accountant.hpp`
- Modify: `src/fx/engine/accountant.cpp`
- Modify: `src/fx/strategy/strategy.hpp`
- Modify: `src/fx/types/types.hpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Add simulator tests that prove:
- market orders generated on bar `t` fill at bar `t+1` open
- limit buys fill only when the next bar low reaches the limit
- limit sells fill only when the next bar high reaches the limit
- no same-bar fills occur
- end-of-run marks open inventory using the last close

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_simulator_tests && ctest --test-dir build -R fx_simulator_tests --output-on-failure`
Expected: FAIL because the FX simulator does not exist yet.

**Step 3: Write minimal implementation**

Implement:
- bar replay loop
- pending order queue from prior closed bar
- next-bar execution rules
- fill creation and accountant integration
- result extraction from simulator/accountant state

Keep the initial scope to one symbol and conservative fills only.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_simulator_tests && ctest --test-dir build -R fx_simulator_tests --output-on-failure`
Expected: PASS.

### Task 7: Add an FX executor and wire mode selection into the main binary

**Files:**
- Create: `tests/fx/fx_execution_tests.cpp`
- Create: `src/fx/exec/execution.hpp`
- Create: `src/fx/exec/execution.cpp`
- Modify: `src/main.cpp`
- Modify: `README.md`
- Modify: `env.example`
- Modify: `tests/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Add tests that prove:
- `KARO_BACKTEST_MODE=fx_candles` selects the FX path
- FX config resolves symbol/timeframe/local cache root correctly
- Polymarket mode still selects the existing path
- result printing handles FX runs without binary outcome semantics

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_execution_tests && ctest --test-dir build -R fx_execution_tests --output-on-failure`
Expected: FAIL because the mode selector and FX executor do not exist yet.

**Step 3: Write minimal implementation**

Implement:
- `FxBacktestExecutor`
- runtime mode parsing in `main.cpp`
- FX env/config handling
- FX result printing
- documentation updates for local Forex file placement

Keep the current Polymarket env vars and behavior intact when mode is not `fx_candles`.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_execution_tests && ctest --test-dir build -R fx_execution_tests --output-on-failure`
Expected: PASS.

### Task 8: Add a small end-to-end FX run against local sample data

**Files:**
- Modify: `tests/fx/fx_feed_tests.cpp`
- Modify: `tests/fx/fx_simulator_tests.cpp`
- Modify: `tests/fx/fx_execution_tests.cpp`
- Create: `tests/fx/fixtures/EURUSD_M1.csv`

**Step 1: Write the failing test**

Add one deterministic end-to-end case that:
- loads a local fixture CSV
- opens the FX feed
- runs a proving strategy
- verifies fills, position state, and final PnL fields

**Step 2: Run test to verify it fails**

Run: `cmake --build build --target fx_feed_tests fx_simulator_tests fx_execution_tests && ctest --test-dir build -R 'fx_feed_tests|fx_simulator_tests|fx_execution_tests' --output-on-failure`
Expected: FAIL until the full path is wired.

**Step 3: Write minimal implementation**

Add only the smallest glue needed so the full FX path passes end-to-end against local fixture data.

**Step 4: Run test to verify it passes**

Run: `cmake --build build --target fx_feed_tests fx_simulator_tests fx_execution_tests && ctest --test-dir build -R 'fx_feed_tests|fx_simulator_tests|fx_execution_tests' --output-on-failure`
Expected: PASS.

### Task 9: Run regression checks for the existing Polymarket path

**Files:**
- Verify only

**Step 1: Build representative existing targets**

Run: `cmake --build build --target karo_backtest simulator_tests execution_tests feed_tests -j8`
Expected: PASS.

**Step 2: Run focused existing tests**

Run: `ctest --test-dir build -R 'simulator_tests|execution_tests|feed_tests|loader_tests' --output-on-failure`
Expected: PASS.

**Step 3: Run the new FX test suite**

Run: `ctest --test-dir build -R 'fx_' --output-on-failure`
Expected: PASS.

**Step 4: Verify docs and runtime examples**

Run: `rg -n "fx_candles|forex" README.md env.example src/main.cpp`
Expected: the new mode, config, and local file layout are documented consistently.

### Task 10: Commit in small vertical slices

**Files:**
- Commit only

**Step 1: Commit FX loader and feed slice**

```bash
git add tests/fx/fx_loader_tests.cpp tests/fx/fx_feed_tests.cpp src/fx/data/loader.hpp src/fx/data/loader.cpp src/fx/feed/feed.hpp src/fx/feed/feed.cpp tests/CMakeLists.txt src/CMakeLists.txt
git commit -m "feat: add fx candle data loading"
```

**Step 2: Commit FX engine slice**

```bash
git add tests/fx/fx_types_header_self_contained_test.cpp tests/fx/fx_accountant_tests.cpp tests/fx/fx_strategy_tests.cpp tests/fx/fx_simulator_tests.cpp src/fx/types/types.hpp src/fx/engine/accountant.hpp src/fx/engine/accountant.cpp src/fx/engine/simulator.hpp src/fx/engine/simulator.cpp src/fx/strategy/strategy.hpp src/fx/strategy/strategy.cpp
git commit -m "feat: add fx candle simulator"
```

**Step 3: Commit runtime wiring slice**

```bash
git add tests/fx/fx_execution_tests.cpp tests/fx/fixtures/EURUSD_M1.csv src/fx/exec/execution.hpp src/fx/exec/execution.cpp src/main.cpp README.md env.example
git commit -m "feat: wire fx candle backtest mode"
```
