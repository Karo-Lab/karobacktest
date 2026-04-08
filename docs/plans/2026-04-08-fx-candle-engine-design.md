# FX Candle Engine Design

## Goal

Extend `karo_backtest` to support offline Forex backtesting from predownloaded
`1m` candlestick CSVs without damaging the existing Polymarket HFT engine.

The FX path should:

- read local raw files from `.karo-backtest-cache/forex/`
- use a conservative bar-based execution model
- keep the existing Polymarket runtime behavior intact
- reuse shared shell pieces where that does not force fake abstractions

## Problem

The current engine is not just tied to a data provider. It is tied to a market
model:

- two-token binary market state
- prices constrained to `0..1`
- order-book depth and queue-position modeling
- maker/taker fills based on event replay
- terminal settlement to `UP=1, DOWN=0` or the reverse

That is the right model for Polymarket HFT, but it does not fit Forex `1m`
OHLCV data. Candle bars do not contain the market microstructure needed for the
existing fill model, and spot FX does not have binary settlement semantics.

## Decision

Add a second engine stack for FX candles and keep the Polymarket engine as a
specialized sibling.

The runtime entry point will choose a mode:

- `polymarket_hft`
- `fx_candles`

The mode switch will happen at the shell boundary, not deep inside the current
simulator, matching, and accounting code.

## Data Model

FX raw input will use the fixed schema:

- `datetime`
- `open`
- `high`
- `low`
- `close`
- `volume`

All of:

- `open`
- `high`
- `low`
- `close`
- `volume`

must parse as numeric values.

Expected local layout:

- `.karo-backtest-cache/forex/<symbol>/<timeframe>.csv`

Examples:

- `.karo-backtest-cache/forex/EURUSD/M1.csv`
- `.karo-backtest-cache/forex/GBPUSD/M1.csv`

This path is intentionally separate from the Polymarket cache tree because the
FX files are predownloaded local inputs, not artifacts fetched through the
existing API-backed loader.

## Architecture

### Shared Shell

The existing binary should remain the top-level entry point, but it needs a
thin runtime selector.

Shared shell responsibilities:

- mode/config parsing
- cache root resolution
- top-level result printing
- selecting the correct feed and engine stack

This keeps the user experience simple while avoiding a false shared core that
forces the Polymarket and FX engines into the same internal model.

### Polymarket Stack

The current Polymarket path remains intact:

- `src/data/*`
- `src/feed/*`
- `src/engine/*`
- `src/exec/*`
- `src/strategy/*`

Any shared-shell extraction must preserve current behavior.

### FX Stack

Add sibling FX modules:

- `src/fx/data/*`
- `src/fx/feed/*`
- `src/fx/engine/*`
- `src/fx/exec/*`
- optionally `src/fx/strategy/*` or an adapter layer if strategy contracts
  diverge

The FX stack owns:

- CSV loading and validation
- local file discovery
- bar replay
- bar-based order execution
- mark-to-market PnL
- FX-specific result extraction

## FX Execution Model

The first FX engine will use a conservative next-bar model because only candle
data is available.

Rules:

1. A strategy reads a closed bar at time `t`.
2. Orders emitted from that bar become eligible on bar `t+1`.
3. Market orders fill at bar `t+1` open.
4. Limit buy orders fill if bar `t+1` low is less than or equal to the limit.
5. Limit sell orders fill if bar `t+1` high is greater than or equal to the
   limit.

This avoids pretending the engine knows intrabar event ordering that the data
does not contain.

## FX State Model

The FX path should not reuse the Polymarket `MarketState` because that type is
binary-market specific.

The FX runtime needs its own state with:

- symbol
- timeframe
- current bar
- previous bar
- current position
- cash
- equity
- open orders
- fill history
- trade history

For v1, keep scope intentionally narrow:

- one symbol per run
- one timeframe per run
- long and short support
- market and limit orders
- fixed commission and optional fixed spread/slippage assumptions

## PnL And Accounting

The FX engine must use mark-to-market accounting, not binary settlement.

Required behavior:

- buys and sells update position and cash
- open inventory is marked using the latest close
- equity curve is available throughout the run
- end-of-run results do not depend on `UP`/`DOWN` settlement

This logic should live in a dedicated FX accountant instead of trying to bend
the existing `Accountant` around a different market model.

## Strategy Contract

There are two valid ways to handle strategies:

1. Keep a separate FX strategy interface tailored to bar data.
2. Add a thin adapter layer so a generic top-level runner can hold either
   strategy type.

The first version should prefer clarity over premature unification. If the FX
strategy inputs are materially different from Polymarket event batches, use a
separate contract and adapt at the shell boundary.

## CLI And Configuration

Add a mode selector such as:

- `KARO_BACKTEST_MODE=polymarket_hft`
- `KARO_BACKTEST_MODE=fx_candles`

Or equivalent CLI flags if the runtime is moved to command-line parsing later.

For FX mode, minimum configuration:

- cache root
- symbol
- timeframe
- path under `.karo-backtest-cache/forex/`
- optional start/end filter
- commission
- spread assumption

The current Polymarket env vars should continue to work unchanged in
`polymarket_hft` mode.

## Testing Strategy

The FX engine should be built test-first with focused synthetic cases before it
is wired into the main binary.

Required test areas:

- CSV schema validation
- local FX file resolution
- chronological bar replay
- next-bar market fills
- next-bar limit fills
- mark-to-market PnL
- end-to-end FX run through the top-level binary
- regression tests proving Polymarket mode still builds and behaves as before

## Non-Goals

The first FX candle engine will not attempt to model:

- queue position
- L2 depth
- exchange latency
- intrabar tick ordering
- portfolio allocation across many symbols
- realistic bid/ask reconstruction from mid-only candles

Those can be added later with better data, but they should not shape the first
engine.

## Risks

1. Over-sharing abstractions too early will either pollute the Polymarket path
   or cripple the FX design.
2. Same-bar fills would create false precision with the available data.
3. Reusing the current accountant or market state would leak binary-market
   assumptions into the FX stack.
4. The main binary can become cluttered if mode selection is not pushed into a
   dedicated runtime/config boundary.

## Recommendation

Implement the FX candle engine as a sibling stack behind a shared shell.

Start with:

- offline CSV loading from `.karo-backtest-cache/forex/`
- one-symbol `1m` runs
- conservative next-bar execution
- separate FX accountant and result model
- top-level mode selection

Only after that works should the codebase pull common pieces upward for reuse.
