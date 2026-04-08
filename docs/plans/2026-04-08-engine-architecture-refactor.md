# Engine Architecture Refactor Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Restructure the repository so engines and strategies have explicit ownership boundaries, while preserving the working Polymarket and FX candle backtest paths.

**Architecture:** Keep one `karo_backtest` binary, move engine code into explicit engine modules, keep strategy contracts engine-specific, and extract only truly shared runner and result logic into common application layers. This is a structural refactor, not a behavior rewrite.

**Tech Stack:** CMake, C++20, existing project test executables under `tests/`

---

### Task 1: Create explicit engine and strategy directories

**Files:**
- Create: `src/app/.gitkeep`
- Create: `src/common/.gitkeep`
- Create: `src/engines/polymarket/.gitkeep`
- Create: `src/engines/fx/.gitkeep`
- Create: `src/strategies/polymarket/.gitkeep`
- Create: `src/strategies/fx/.gitkeep`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

No new runtime behavior is introduced in this step. The guard is the existing build graph.

**Step 2: Run verification to capture the current baseline**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target karo_backtest fx_strategy_tests execution_tests -j8
```

Expected: configure and build succeed before the structural move starts.

**Step 3: Write the minimal implementation**

- create the target directory skeleton
- update `src/CMakeLists.txt` comments or source grouping only if needed to reflect the new structure without moving code yet

**Step 4: Run verification to confirm no regressions**

Run:
```bash
cmake --build build --target karo_backtest fx_strategy_tests execution_tests -j8
```

Expected: PASS

**Step 5: Commit**

```bash
git add src/CMakeLists.txt src/app/.gitkeep src/common/.gitkeep src/engines/polymarket/.gitkeep src/engines/fx/.gitkeep src/strategies/polymarket/.gitkeep src/strategies/fx/.gitkeep
git commit -m "refactor: add explicit engine architecture skeleton"
```

### Task 2: Move Polymarket sources under an explicit engine module

**Files:**
- Move: `src/data/loader.hpp`
- Move: `src/data/loader.cpp`
- Move: `src/feed/feed.hpp`
- Move: `src/feed/feed.cpp`
- Move: `src/engine/accountant.hpp`
- Move: `src/engine/accountant.cpp`
- Move: `src/engine/latency.hpp`
- Move: `src/engine/latency.cpp`
- Move: `src/engine/matching.hpp`
- Move: `src/engine/matching.cpp`
- Move: `src/engine/queue.hpp`
- Move: `src/engine/queue.cpp`
- Move: `src/engine/simulator.hpp`
- Move: `src/engine/simulator.cpp`
- Move: `src/engine/universes.hpp`
- Move: `src/engine/universes.cpp`
- Move: `src/exec/execution.hpp`
- Move: `src/exec/execution.cpp`
- Modify: `src/CMakeLists.txt`
- Modify: Polymarket tests under `tests/data`, `tests/feed`, `tests/engine`, `tests/exec`

**Step 1: Write the failing test**

Choose one include-sensitive test to catch path breakage early.

Run:
```bash
cmake --build build --target loader_tests feed_tests execution_tests -j8
```

Expected after the first path move and before include fixes: FAIL with missing include paths.

**Step 2: Run the focused failing build**

Run the same command immediately after the first move but before fixing includes.

Expected: FAIL

**Step 3: Write the minimal implementation**

- move Polymarket files into `src/engines/polymarket/...`
- update include paths with minimal namespace churn
- update `src/CMakeLists.txt`
- update affected tests to include the new paths

**Step 4: Run verification to confirm the move**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target loader_tests feed_tests execution_tests -j8
ctest --test-dir build -R 'loader_tests|feed_tests|execution_tests' --output-on-failure
```

Expected: PASS

**Step 5: Commit**

```bash
git add src/CMakeLists.txt src/engines/polymarket tests/data tests/feed tests/engine tests/exec
git commit -m "refactor: move polymarket engine under explicit module"
```

### Task 3: Move FX sources under an explicit engine module

**Files:**
- Move: `src/fx/data/loader.hpp`
- Move: `src/fx/data/loader.cpp`
- Move: `src/fx/feed/feed.hpp`
- Move: `src/fx/feed/feed.cpp`
- Move: `src/fx/engine/accountant.hpp`
- Move: `src/fx/engine/accountant.cpp`
- Move: `src/fx/engine/simulator.hpp`
- Move: `src/fx/engine/simulator.cpp`
- Move: `src/fx/exec/execution.hpp`
- Move: `src/fx/exec/execution.cpp`
- Move: `src/fx/types/types.hpp`
- Modify: `src/CMakeLists.txt`
- Modify: tests under `tests/fx`

**Step 1: Write the failing test**

Run:
```bash
cmake --build build --target fx_loader_tests fx_feed_tests fx_execution_tests -j8
```

Expected after the first path move and before include fixes: FAIL with missing FX include paths.

**Step 2: Run the focused failing build**

Run the same command immediately after the first move but before fixing includes.

Expected: FAIL

**Step 3: Write the minimal implementation**

- move FX engine files into `src/engines/fx/...`
- update include paths and CMake source paths
- update FX tests

**Step 4: Run verification to confirm the move**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target fx_loader_tests fx_feed_tests fx_accountant_tests fx_strategy_tests fx_simulator_tests fx_execution_tests -j8
ctest --test-dir build -R 'fx_' --output-on-failure
```

Expected: PASS

**Step 5: Commit**

```bash
git add src/CMakeLists.txt src/engines/fx tests/fx
git commit -m "refactor: move fx engine under explicit module"
```

### Task 4: Move strategies into explicit engine-specific strategy modules

**Files:**
- Move: `src/strategy/strategy.hpp`
- Move: `src/strategy/strategy.cpp`
- Move: `src/fx/strategy/strategy.hpp`
- Move: `src/fx/strategy/strategy.cpp`
- Modify: `src/main.cpp`
- Modify: `src/CMakeLists.txt`
- Modify: `tests/exec/execution_factory_test.cpp`
- Modify: `tests/exec/execution_tests.cpp`
- Modify: `tests/fx/fx_strategy_tests.cpp`
- Modify: `tests/fx/fx_simulator_tests.cpp`
- Modify: `tests/fx/fx_execution_tests.cpp`

**Step 1: Write the failing test**

Run:
```bash
cmake --build build --target fx_strategy_tests execution_tests -j8
```

Expected after the first move and before include fixes: FAIL

**Step 2: Run the focused failing build**

Run the same command immediately after the first move but before fixing includes.

Expected: FAIL

**Step 3: Write the minimal implementation**

- move Polymarket strategy files into `src/strategies/polymarket`
- move FX strategy files into `src/strategies/fx`
- rename interfaces only if the compile surface requires it in this slice
- update all includes and call sites

**Step 4: Run verification to confirm the move**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target fx_strategy_tests fx_execution_tests execution_tests -j8
ctest --test-dir build -R 'fx_strategy_tests|fx_execution_tests|execution_tests' --output-on-failure
```

Expected: PASS

**Step 5: Commit**

```bash
git add src/CMakeLists.txt src/main.cpp src/strategies/polymarket src/strategies/fx tests/exec tests/fx
git commit -m "refactor: move strategies into engine-specific modules"
```

### Task 5: Extract the shared application shell

**Files:**
- Create: `src/app/runtime.hpp`
- Create: `src/app/runtime.cpp`
- Create: `src/app/result_print.hpp`
- Create: `src/app/result_print.cpp`
- Modify: `src/main.cpp`
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

Use the binary smoke run as the behavioral guard.

Run:
```bash
KARO_BACKTEST_MODE=fx_candles KARO_BACKTEST_CACHE_ROOT=/tmp/karo-fx-mvp KARO_BACKTEST_FX_SYMBOL=EURUSD KARO_BACKTEST_FX_TIMEFRAME=M1 KARO_BACKTEST_FX_INITIAL_CASH=1000 ./build/karo_backtest
```

Expected before the refactor: existing smoke output appears.

**Step 2: Run the smoke command after the first extraction cut**

Expected before wiring is complete: FAIL to compile or run due to moved functions.

**Step 3: Write the minimal implementation**

- move runtime mode parsing and dispatch helpers out of `main.cpp`
- move result printing helpers into `src/app`
- keep `main.cpp` as a thin delegating entrypoint

**Step 4: Run verification to confirm the shell extraction**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target karo_backtest fx_execution_tests execution_tests -j8
ctest --test-dir build -R 'fx_execution_tests|execution_tests' --output-on-failure
KARO_BACKTEST_MODE=fx_candles KARO_BACKTEST_CACHE_ROOT=/tmp/karo-fx-mvp KARO_BACKTEST_FX_SYMBOL=EURUSD KARO_BACKTEST_FX_TIMEFRAME=M1 KARO_BACKTEST_FX_INITIAL_CASH=1000 ./build/karo_backtest
```

Expected: PASS and smoke output still prints

**Step 5: Commit**

```bash
git add src/CMakeLists.txt src/main.cpp src/app
git commit -m "refactor: extract shared application runtime shell"
```

### Task 6: Move truly shared helpers into a common module

**Files:**
- Create or modify: `src/common/*`
- Modify: `src/util/util.hpp`
- Modify: `src/util/util.cpp`
- Modify: engine includes as needed
- Modify: `src/CMakeLists.txt`

**Step 1: Write the failing test**

No dedicated new behavior is added. Use the existing compile/test surface.

**Step 2: Run the baseline verification**

Run:
```bash
cmake --build build --target karo_backtest fx_execution_tests execution_tests loader_tests feed_tests -j8
```

Expected: PASS before helper moves.

**Step 3: Write the minimal implementation**

- move only generic helpers into `src/common`
- do not move engine-specific domain types
- update includes minimally

**Step 4: Run verification to confirm helper extraction**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target karo_backtest loader_tests feed_tests execution_tests fx_loader_tests fx_feed_tests fx_accountant_tests fx_strategy_tests fx_simulator_tests fx_execution_tests -j8
ctest --test-dir build -R 'loader_tests|feed_tests|execution_tests|fx_' --output-on-failure
```

Expected: PASS

**Step 5: Commit**

```bash
git add src/CMakeLists.txt src/common src/util
git commit -m "refactor: extract common runtime utilities"
```

### Task 7: Final boundary cleanup

**Files:**
- Modify: `src/CMakeLists.txt`
- Modify: any remaining includes under `src/` and `tests/`
- Optional docs update: `README.md`

**Step 1: Write the failing test**

Use a full focused build and test pass as the final boundary guard.

**Step 2: Run the baseline verification**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target karo_backtest loader_tests feed_tests execution_tests fx_loader_tests fx_feed_tests fx_accountant_tests fx_strategy_tests fx_simulator_tests fx_execution_tests -j8
```

Expected: PASS before cleanup

**Step 3: Write the minimal implementation**

- remove stale include paths and obsolete comments
- make source grouping in CMake mirror the new architecture clearly
- update `README.md` only if the repo layout description is now inaccurate

**Step 4: Run final verification**

Run:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target karo_backtest loader_tests feed_tests execution_tests fx_loader_tests fx_feed_tests fx_accountant_tests fx_strategy_tests fx_simulator_tests fx_execution_tests -j8
ctest --test-dir build -R 'loader_tests|feed_tests|execution_tests|fx_' --output-on-failure
KARO_BACKTEST_MODE=fx_candles KARO_BACKTEST_CACHE_ROOT=/tmp/karo-fx-mvp KARO_BACKTEST_FX_SYMBOL=EURUSD KARO_BACKTEST_FX_TIMEFRAME=M1 KARO_BACKTEST_FX_INITIAL_CASH=1000 ./build/karo_backtest
```

Expected: PASS

**Step 5: Commit**

```bash
git add src/CMakeLists.txt src README.md tests
git commit -m "refactor: finalize engine architecture boundaries"
```
