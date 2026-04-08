#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fx {

struct FxBar {
  std::uint64_t datetime = 0U;
  double open = 0.0;
  double high = 0.0;
  double low = 0.0;
  double close = 0.0;
  double volume = 0.0;
};

enum class FxOrderSide { Buy, Sell };

enum class FxOrderType { Market, Limit };

struct FxOrder {
  std::string symbol;
  FxOrderSide side = FxOrderSide::Buy;
  FxOrderType type = FxOrderType::Market;
  double qty = 0.0;
  std::optional<double> limit_price = std::nullopt;
  std::uint64_t created_at = 0U;
  std::string client_id;
};

struct FxFill {
  std::string symbol;
  std::string client_id;
  FxOrderSide side = FxOrderSide::Buy;
  double price = 0.0;
  double qty = 0.0;
  double fee = 0.0;
  std::uint64_t ts = 0U;
};

struct FxPosition {
  double quantity = 0.0;
  double avg_price = 0.0;
  double realized_pnl = 0.0;
};

struct FxMarketState {
  std::string symbol;
  std::string timeframe;
  FxBar previous_bar{};
  FxBar current_bar{};
  FxPosition position{};
  double cash = 0.0;
  double equity = 0.0;
};

struct FxBacktestResult {
  std::string symbol;
  std::string timeframe;
  double total_pnl = 0.0;
  double realized_pnl = 0.0;
  double unrealized_pnl = 0.0;
  double total_fees = 0.0;
  std::uint64_t num_fills = 0U;
  std::uint64_t start_ts = 0U;
  std::uint64_t end_ts = 0U;
};

} // namespace fx
