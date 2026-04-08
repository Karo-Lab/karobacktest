#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace fx {

enum class FxSide : std::int8_t {
  Buy = 1,
  Sell = -1,
};

enum class FxOrderType : std::int8_t {
  Market = 0,
  Limit = 1,
};

struct FxBar {
  std::uint64_t datetime = 0U;
  double open = 0.0;
  double high = 0.0;
  double low = 0.0;
  double close = 0.0;
  double volume = 0.0;
};

struct FxOrder {
  std::string client_id;
  FxOrderType type = FxOrderType::Market;
  FxSide side = FxSide::Buy;
  double price = 0.0;
  double quantity = 0.0;
  std::uint64_t created_at = 0U;
};

struct FxFill {
  std::string order_id;
  FxSide side = FxSide::Buy;
  double price = 0.0;
  double quantity = 0.0;
  double fee = 0.0;
  std::uint64_t datetime = 0U;
};

struct FxPosition {
  double quantity = 0.0;
  double average_price = 0.0;
};

struct FxMarketState {
  std::string symbol;
  std::string timeframe;
  std::optional<FxBar> previous_bar = std::nullopt;
  std::optional<FxBar> current_bar = std::nullopt;
  FxPosition position{};
  double cash = 0.0;
  double equity = 0.0;
};

struct FxBacktestResult {
  std::string symbol;
  std::string timeframe;
  double realized_pnl = 0.0;
  double unrealized_pnl = 0.0;
  double total_pnl = 0.0;
  double total_fees = 0.0;
  std::uint32_t num_trades = 0U;
  std::uint64_t start_datetime = 0U;
  std::uint64_t end_datetime = 0U;
};

} // namespace fx
