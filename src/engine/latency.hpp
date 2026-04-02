#pragma once

#include "types/types.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

class ILatencyModel {
public:
  virtual ~ILatencyModel() = default;

  /// Calculate entry latency from strategy to exchange.
  ///
  /// Args:
  ///   - local_ts: local timestamp in nanoseconds when order is submitted.
  ///   - order: Order being submitted (optional, for order-specific latency).
  ///
  /// Returns:
  ///   - Entry latency in nanoseconds.
  ///   - Negative meant rejection.
  virtual std::uint64_t entry(std::uint64_t local_ts,
                              std::optional<EngineTypes::Order*> order) = 0;

  /// Calculate response latency from exchange to strategy
  ///
  /// Args:
  ///   - exch_ts: exchange timestamp in nanosecons when order was processed
  ///   - order: Order being repsonsed to (optional)
  ///
  /// Returns:
  ///   - Response latency in nanoseconds
  virtual std::uint64_t response(std::uint64_t exch_ts,
                                 std::optional<EngineTypes::Order*> order) = 0;

  /// Calulate exchange feed (market data) latency
  ///
  /// Args:
  ///   - exch_ts: Exchange timestamp of the market event
  ///
  /// Returns:
  ///   - Feed latency in nanoseconds
  virtual std::uint64_t feed_latency(std::uint64_t exch_ts) = 0;
};

namespace LatencyModels {
constexpr std::uint64_t MS_TO_NS = 1'000'000;
class NoLatencyModel {};

class ConstantLatencyModel : ILatencyModel {
private:
  std::uint64_t entry_latency_ns = 100'000'000;   // 100ms default
  std::uint64_t response_latency_ns = 50'000'000; // 50ms default
  std::uint64_t feed_latency_ns = 50'000'000;     // 50ms default
  std::uint64_t jitter_ns = 20'000'000;           // 20ms default

public:
  ConstantLatencyModel() = default;
  ConstantLatencyModel(std::uint64_t entry_latency_ns,
                       std::uint64_t response_latency_ns,
                       std::uint64_t feed_latency_ns, std::uint64_t jitter_ns)
      : entry_latency_ns(entry_latency_ns),
        response_latency_ns(response_latency_ns),
        feed_latency_ns(feed_latency_ns), jitter_ns(jitter_ns) {}

  ConstantLatencyModel from_ms();
  std::uint64_t add_jitter(std::uint64_t base_latency);
  std::uint64_t feed_latency(std::uint64_t exch_ts) override;
  std::uint64_t response(std::uint64_t exch_ts,
                         std::optional<EngineTypes::Order*> order) override;
  std::uint64_t entry(std::uint64_t local_ts,
                      std::optional<EngineTypes::Order*> order) override;
};

class InterpLatencyModel : ILatencyModel {};

class PolymarketLatencyModel : ILatencyModel {};
} // namespace LatencyModels
