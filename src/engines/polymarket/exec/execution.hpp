#pragma once

#include "engines/polymarket/feed/feed.hpp"
#include "engines/polymarket/engine/matching.hpp"
#include "engines/polymarket/engine/queue.hpp"
#include "engines/polymarket/engine/simulator.hpp"
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

struct ExecutorConfig {
  float initial_capital;
  float taker_fee;
  float maker_fee;
  float maker_rebate;

  QueueModelType queue_model_type;
};

/// Core backtest execution engine
///
/// Manage lifecycle of backtest execution
///     - Initializes reusable simulation components
///     - executes individual markets with proper reset
///     - extract results in standardized format
class BacktestExecutor {
private:
  ExecutorConfig executor_config;
  std::unique_ptr<IStrategy> strategy;
  Simulator simulator;

public:
  explicit BacktestExecutor(ExecutorConfig config,
                            std::unique_ptr<IStrategy> strategy_ptr = nullptr)
      : executor_config(config), strategy(std::move(strategy_ptr)) {}

  /// Create queue model based on configuration
  std::unique_ptr<IQueueModel> create_queue_model() const;

  /// Execute backtest on a single market
  ///
  /// Args:
  ///   - slug: market identifier
  ///   - session: mapped feed session
  ///   - win_outcome: UP or DOWN winner
  BacktestResult execute(std::string slug, feed::BacktestFeedSession &session,
                         std::int8_t win_outcome);

  /// Extract backtest result from simulator state
  BacktestResult extract_result(const std::string &slug,
                                std::int8_t win_outcome);

  // Reset strategy state, usually called when a trading event settle
  void reset_strategy();
};
