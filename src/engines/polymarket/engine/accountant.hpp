#pragma once

#include <cstdint>
#include <deque>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace EngineTypes {
struct Fill;
struct AccountingHistory;
struct AccountantStats;
} // namespace EngineTypes

constexpr float INITIAL_CAPITAL = 10000.0;

constexpr std::int8_t BID = 1;
constexpr std::int8_t ASK = -1;

constexpr std::int8_t UP_TOKEN = 0;
constexpr std::int8_t DOWN_TOKEN = 1;

constexpr std::int8_t FILL_TAKER = 0;
constexpr std::int8_t FILL_MAKER = 1;

class Positions {
private:
  struct PositionLot {
    std::uint64_t ts;
    float price;
    float quantity;
  };

  std::string token_id;

  float realized_pnl = 0.0;
  float total_fee_ = 0.0;

  alignas(64) std::deque<PositionLot> lots;

public:
  float reset();
  float get_quantity() const;
  float get_total_fee();
  float &set_total_fee();
  float avg_price();
  float get_cost_basis();
  float unrealized_pnl(float current_price);
  void add_lot(float price, float qty, std::uint64_t ts);
  float close_lots_fifo(float sell_price, float sell_qty);
  float settle(float settlement_price);
};

class Accountant {
private:
  alignas(std::hardware_destructive_interference_size) Positions up_position;
  alignas(std::hardware_destructive_interference_size) Positions down_position;
  float initial_capital = INITIAL_CAPITAL;
  float cash = INITIAL_CAPITAL;
  float maker_fees = 0.0;
  float taker_fees = 0.0;
  std::uint32_t num_fills = 0;
  std::vector<EngineTypes::AccountingHistory> history;

  // PnL Attribution
  float trading_pnl = 0.0;
  float settlement_pnl = 0.0;

  // Inventory tracking
  float max_up_position = 0.0;
  float max_down_position = 0.0;
  float max_capital_deployed = 0.0;
  std::uint64_t total_exposure_ns = 0;
  std::optional<std::uint64_t> exposure_start_ts = std::nullopt;

  // Buy/Sell tracking
  float buy_volume = 0;
  float sell_volume = 0;
  std::uint32_t num_buys = 0;
  std::uint32_t num_sells = 0;

public:
  void reset();
  std::optional<float> record_fill(const EngineTypes::Fill &fill);
  std::optional<float> record_fills(const std::span<EngineTypes::Fill> fills);
  const Positions *get_position(const std::int8_t token_id) const;
  Positions *get_position(const std::int8_t token_id);
  float up_quantity();
  float down_quantity();
  float up_avg_price();
  float down_avg_price();
  float up_cost_basis();
  float down_cost_basis();
  float realized_pnl();
  float unrealized_pnl();
  float total_pnl();
  float total_fees();
  float net_pnl();
  float gross_pnl();
  float net_atttributed_pnl();
  float trading_pnl_value() const;
  float settlement_pnl_value() const;
  float maker_fees_total() const;
  float taker_fees_total() const;
  std::uint32_t num_buys_count() const;
  std::uint32_t num_sells_count() const;
  float max_up_position_value() const;
  float max_down_position_value() const;
  float max_capital_deployed_value() const;
  float exposure_ratio(std::uint64_t total_duration_ns);
  float equity();
  float return_pct(float up_price, float down_price);
  const float settle(bool up_wins, std::uint64_t settle_ts);
  void record_snapshot(std::uint64_t ts);
  std::span<const EngineTypes::AccountingHistory> get_history();
  EngineTypes::AccountantStats stats();
  std::string summary();
};

struct IFeeModel {
  virtual ~IFeeModel() = default;
  virtual float maker_fee(float current_price, float qty) = 0;
  virtual float taker_fee(float current_price, float qty) = 0;
  virtual float effective_rate(float price) = 0;
  virtual float effective_rate_bps(float price) = 0;
};
