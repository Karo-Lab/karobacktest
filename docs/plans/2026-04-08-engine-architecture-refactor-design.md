# Engine Architecture Refactor Design

## Goal

Refactor the codebase so multiple backtest engines can coexist without pretending they share the same market model. The runner should remain shared, engines should be isolated by domain, and strategies should bind explicitly to the engine contract they target.

This design keeps the current FX candle MVP and Polymarket HFT path working while making room for future engines such as stocks or crypto.

## Problem

The repository currently mixes two architectural ideas:

- the original Polymarket stack lives in generic-looking paths such as `src/engine`, `src/feed`, and `src/strategy`
- the new FX candle stack lives under `src/fx/...`

This creates a false impression that the root `src/*` modules are generic, when they are actually Polymarket-specific. If more engines are added under the current pattern, the layout will become increasingly uneven and harder to reason about.

The deeper issue is not the number of binaries. The issue is that engine boundaries are implicit instead of explicit.

## Requirements

- preserve the working Polymarket and FX paths during the refactor
- keep a shared outer shell for config, execution, and reporting
- allow each engine family to define its own strategy contract
- avoid a fake universal strategy API that leaks engine-specific types
- keep the runtime entrypoint simple for local use
- make it straightforward to add future engines with minimal cross-talk

## Non-Goals

- no plugin system in this phase
- no attempt to unify Polymarket and FX strategy callbacks into one callback signature
- no multiple-binary split unless operational needs later justify it
- no functional behavior changes to either engine during the structural refactor

## Approaches

### 1. Recommended: shared app with explicit engine modules

Use one binary and move engines into explicit namespaces and directories:

- `src/app`
- `src/common`
- `src/engines/polymarket`
- `src/engines/fx`
- later `src/engines/stocks`, `src/engines/crypto`, etc.

Strategies also become explicit:

- `src/strategies/polymarket`
- `src/strategies/fx`

This keeps the operational surface small while making engine boundaries honest.

### 2. Multiple binaries now

Create one executable per engine, such as `karo_polymarket_backtest` and `karo_fx_backtest`.

This can be appropriate later if engine dependencies or packaging requirements diverge sharply, but it adds build and maintenance complexity before there is evidence that the split is needed.

### 3. Keep current structure and continue extending

This is the cheapest short-term path and the worst long-term path. Generic names at the root will continue to mean "Polymarket by default", and every future engine will have to work around that mismatch.

## Recommendation

Choose approach 1.

Keep one binary for now. Refactor code layout and interfaces so the binary becomes a thin dispatcher over explicit engine modules. If future engines require materially different dependencies or deployment targets, split binaries later.

## Target Architecture

### Shared application layer

`src/app` owns:

- runtime mode selection
- environment/config parsing
- top-level execution dispatch
- standardized result printing
- shared CLI concerns

This layer does not own market semantics.

### Shared common layer

`src/common` owns only components that are truly reusable:

- timestamps, identifiers, generic config helpers
- standardized backtest result types
- shared reporting helpers
- generic math or indicator utilities

If a type contains engine-specific concepts such as Polymarket token settlement or FX bar semantics, it does not belong here.

### Engine modules

Each engine module owns its own:

- feed/data loading
- market state
- order and fill model
- accounting and valuation
- simulator
- execution wrapper
- strategy contract

The initial target is:

- `src/engines/polymarket/...`
- `src/engines/fx/...`

The current root Polymarket files should move under `src/engines/polymarket`, and the current `src/fx` tree should move under `src/engines/fx`.

### Strategy modules

Strategies should be explicit about the engine family they target. A strategy should not branch on engine kind internally.

Examples:

- `IPolymarketStrategy`
- `IFxBarStrategy`

Shared strategy building blocks may still live in `src/common` or `src/strategies/common`, but the top-level strategy interfaces remain engine-specific.

## Why Not One Universal Strategy Interface

The engines represent different market models:

- Polymarket HFT is event-driven and L2-depth-oriented
- FX candle backtesting is bar-driven and conservative next-bar execution

Trying to force both into one universal callback will either:

- leak engine-specific details into the shared interface, or
- collapse the interface down to the lowest common denominator and make advanced engines awkward

The better abstraction boundary is:

- shared runner and standardized output
- engine-specific strategy contracts
- reusable strategy components underneath those contracts

## Runtime Model

Keep one executable, `karo_backtest`, with runtime dispatch by mode.

Example modes:

- `polymarket_hft`
- `fx_candles`

The binary selects an engine module, constructs that engine's config and strategy type, executes it, and prints a standardized result.

This remains simple for local workflows while keeping the code modular.

## Result Standardization

Results should be standardized enough for the outer shell and downstream analysis to remain stable. A shared result envelope can include:

- engine kind
- symbol or market identifier
- start and end timestamps
- trade and fill counts
- realized and unrealized pnl
- fees
- optional engine-specific metrics map

The shared result shape should not erase engine-specific detail; it should provide a stable outer frame with room for engine-specific fields.

## Migration Plan

### Phase 1: directory and namespace normalization

- create `src/app`, `src/common`, `src/engines`, and `src/strategies`
- move current Polymarket files from generic root paths into `src/engines/polymarket`
- move current FX files from `src/fx` into `src/engines/fx`
- update include paths and CMake targets

This phase is structural only. Behavior should remain unchanged.

### Phase 2: shared application boundary

- extract runtime-mode parsing and top-level execution dispatch from `main.cpp` into `src/app`
- standardize result-printing helpers
- make `main.cpp` a thin entrypoint

### Phase 3: strategy contract normalization by engine family

- rename current strategy interfaces so they reflect engine ownership
- place strategy implementations under `src/strategies/<engine>`
- preserve separate contracts for Polymarket and FX

### Phase 4: common utilities cleanup

- move truly shared helpers into `src/common`
- leave engine-specific state and domain types inside each engine

## Testing Strategy

- keep the current FX-focused suite green during every phase
- keep the existing Polymarket tests compiling and running as-is
- add no new behavior assertions during the structural phases unless needed to preserve current semantics
- verify the merged runtime path after each phase with at least one FX smoke run and one Polymarket smoke run if available

## Risks

### Risk: accidental semantic changes during file moves

Mitigation:

- prefer phase-by-phase moves
- keep each commit narrowly scoped
- run focused test suites after each structural slice

### Risk: over-generalizing too early

Mitigation:

- only move genuinely shared code into `src/common`
- keep strategy interfaces engine-specific

### Risk: binary split pressure appearing too early

Mitigation:

- preserve one executable for now
- revisit separate binaries only when dependencies or packaging diverge materially

## Decision Summary

- refactor to explicit engine modules
- keep one binary for now
- keep strategy contracts engine-specific
- standardize the runner and result boundary
- treat this as a structural refactor, not a functional rewrite
