#include "accountant.hpp"
#include "types/types.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

float Positions::reset() {
    const auto settled = settle(0.0F);
    lots.clear();
    realized_pnl = 0.0F;
    total_fee_ = 0.0F;
    return settled;
}

float Positions::get_quantity() const {
    float sum = 0;
    for (std::size_t i = 0; i < lots.size(); ++i) {
        sum += lots[i].quantity;
    }
    
    return sum;
}

float Positions::get_cost_basis() {
    float sum = 0;
    for (std::size_t i = 0; i < lots.size(); ++i) {
        sum += lots[i].price * lots[i].quantity;
    }
    
    return sum;
}

float Positions::avg_price() {
    float qty =  Positions::get_quantity();
    if (qty <= 0.0) {
        return 0.0;
    }
    
    return Positions::get_cost_basis() / qty;
}

float Positions::unrealized_pnl(float current_price) {
    float qty = Positions::get_quantity();
    if (qty <= 0) {
        return 0.0;
    }
    
    return (current_price - Positions::avg_price()) * qty;
}

void Positions::add_lot(float price, float qty, std::uint64_t ts) {
    if (qty > 0.0) {
        lots.push_back(PositionLot {
            .price = price,
            .quantity = qty,
            .ts = ts
        });
    }
}

float Positions::close_lots_fifo(float sell_price, float sell_qty) {
    if (sell_qty <= 0.0) {
        return 0.0;
    }
    
    float pnl = 0.0;
    float remaining_qty = sell_qty;
    
    while (remaining_qty > 0.0 && !lots.empty()) {
        auto lot = lots.front();
        
        if (lot.quantity <= remaining_qty) {
            pnl += (sell_price - lot.price) * lot.quantity;
            remaining_qty -= lot.quantity;
            lots.pop_front();
        } else {
            // Partial close
            pnl += (sell_price - lot.price) * remaining_qty;
            // Update lot with remaining quantity
            lots.front() = PositionLot {
                .price = lot.price,
                .quantity = lot.quantity - remaining_qty,
                .ts = lot.ts
            };
           
           remaining_qty = 0; 
        }
    }
    
    realized_pnl += pnl;
    return pnl;
}

float Positions::settle(float settlement_price) {
    if (lots.empty()) {
        return 0.0;
    }
    
    auto qty = Positions::get_quantity();
    auto pnl = Positions::close_lots_fifo(settlement_price, qty);
    return pnl;
}

float Positions::get_total_fee() {
    return total_fee_;
}

float& Positions::set_total_fee() {
    return total_fee_;
} 

const Positions* Accountant::get_position(const std::int8_t token_id) const {
    if (token_id == UP_TOKEN) {
        return &up_position;
    } else if (token_id == DOWN_TOKEN) {
        return &down_position;
    } else {
        return nullptr;
    }
}

Positions* Accountant::get_position(const std::int8_t token_id) {
    if (token_id == UP_TOKEN) {
        return &up_position;
    } else if (token_id == DOWN_TOKEN) {
        return &down_position;
    } else {
        return nullptr;
    }
}

std::optional<float> Accountant::record_fill(const EngineTypes::Fill& fill) {
    auto position = Accountant::get_position(fill.token_id);
    if (position == nullptr) {
        return std::nullopt;
    }
    
    auto realized_pnl = 0.0;
    
    // Validate inventory before sell to prevent phantom cash
    constexpr float tolerance = 1e-6;
    if (fill.side != BID) {
        if (position->get_quantity() < fill.qty - tolerance) {
            return std::nullopt;
        }
    }
    
    // track exposure time (start timer when first position opens)
    bool had_position_before = up_position.get_quantity() > 0 || down_position.get_quantity() > 0;
    
    // BUY
    if (fill.side == BID) {
        // Add to position
        position->add_lot(fill.price, fill.qty, fill.ts);
        // Deduct cost from cash
        cash -= fill.price * fill.qty;
        // Track buy count and volume
        num_buys += 1;
        buy_volume += fill.qty;
    } 
    // SELL
    else if (fill.side == ASK) {
        // Close posiiton FIFO - contributes to trading pnl
        auto realized_pnl_ = position->close_lots_fifo(fill.price, fill.qty); 
        // Add proceeds to cash
        cash += fill.price * fill.qty;
        // Accumulate trading Pnl
        trading_pnl += realized_pnl_;
        // Track sell count and volume
        num_sells += 1;
        sell_volume += fill.qty;
    } else {
        return std::nullopt;
    }
    
    // Record fees
    cash -= fill.fee;
    position->set_total_fee() += fill.fee;
    
    if (fill.fill_type == FILL_MAKER) {
        maker_fees += fill.fee;
    } 
    else {
        taker_fees += fill.fee;
    }
    
    num_fills += 1;
    
    // Update inventory tracking
    auto current_up = up_position.get_quantity();
    auto current_down = down_position.get_quantity();
    
    max_up_position = std::max(current_up, max_up_position);
    max_down_position = std::max(current_down, max_down_position);
    
    // Track max captial deployed
    auto current_cost = up_position.get_cost_basis() + down_position.get_cost_basis();
    max_capital_deployed = std::max(current_cost, max_capital_deployed);
    
    // Exposure time tracking
    bool has_position_now = current_up > 0 or current_down > 0;
    
    if (!had_position_before && has_position_now) {
        exposure_start_ts = fill.ts;
    } else if (had_position_before && !has_position_now) {
        if (exposure_start_ts) {
            total_exposure_ns += fill.ts - *exposure_start_ts;
            exposure_start_ts = std::nullopt;
        }
    }
    
    return realized_pnl;
}

std::optional<float> Accountant::record_fills(const std::span<EngineTypes::Fill> fills) {
    float total_pnl = 0.0;
    for (const auto &ele : fills) {
        auto filled_pnl = Accountant::record_fill(ele);
        if (!filled_pnl) {
            continue;
        }
        total_pnl += *filled_pnl;
    }
    
    return total_pnl;
}

const float Accountant::settle(bool up_wins, std::uint64_t settle_ts) {
    if (exposure_start_ts && settle_ts > 0) {
        total_exposure_ns += settle_ts - *exposure_start_ts;
        exposure_start_ts = std::nullopt;
    }
    
    auto up_settlement = 0.0;
    auto down_settlement = 0.0;
    
    if (up_wins) {
        up_settlement = 1.0;
        down_settlement = 0.0;
    } else {
        up_settlement = 0.0;
        down_settlement = 1.0;
    }
    
    auto up_qty_before = up_position.get_quantity();
    auto down_qty_before = down_position.get_quantity();
    
    auto up_pnl = up_position.settle(up_settlement);
    auto down_pnl = down_position.settle(down_settlement);
    
    settlement_pnl = up_pnl + down_pnl;
    
    cash += up_qty_before * up_settlement;
    cash += down_qty_before * down_settlement;
    
    return settlement_pnl;
}

void Accountant::record_snapshot(std::uint64_t ts) {
    history.push_back(EngineTypes::AccountingHistory {
        .ts = ts,
        .cash = cash,
        .up_qty = up_position.get_quantity(),
        .down_qty = down_position.get_quantity()
    });
}

void Accountant::reset() {
    up_position.reset();
    down_position.reset();
    cash = initial_capital;
    maker_fees = 0.0F;
    taker_fees = 0.0F;
    num_fills = 0;
    history.clear();
    trading_pnl = 0.0F;
    settlement_pnl = 0.0F;
    max_up_position = 0.0F;
    max_down_position = 0.0F;
    max_capital_deployed = 0.0F;
    total_exposure_ns = 0U;
    exposure_start_ts = std::nullopt;
    buy_volume = 0.0F;
    sell_volume = 0.0F;
    num_buys = 0U;
    num_sells = 0U;
}

float Accountant::up_quantity() {
    return up_position.get_quantity();
}

float Accountant::down_quantity() {
    return down_position.get_quantity();
}

float Accountant::up_avg_price() {
    return up_position.avg_price();
}

float Accountant::down_avg_price() {
    return down_position.avg_price();
}

float Accountant::up_cost_basis() {
    return up_position.get_cost_basis();
}

float Accountant::down_cost_basis() {
    return down_position.get_cost_basis();
}

float Accountant::realized_pnl() {
    return trading_pnl + settlement_pnl;
}

float Accountant::unrealized_pnl() {
    return 0.0F;
}

float Accountant::total_pnl() {
    return gross_pnl();
}

float Accountant::total_fees() {
    return maker_fees + taker_fees;
}

float Accountant::net_pnl() {
    return gross_pnl() - total_fees();
}

float Accountant::gross_pnl() {
    return trading_pnl + settlement_pnl;
}

float Accountant::net_atttributed_pnl() {
    return net_pnl();
}

float Accountant::trading_pnl_value() const {
    return trading_pnl;
}

float Accountant::settlement_pnl_value() const {
    return settlement_pnl;
}

float Accountant::maker_fees_total() const {
    return maker_fees;
}

float Accountant::taker_fees_total() const {
    return taker_fees;
}

std::uint32_t Accountant::num_buys_count() const {
    return num_buys;
}

std::uint32_t Accountant::num_sells_count() const {
    return num_sells;
}

float Accountant::max_up_position_value() const {
    return max_up_position;
}

float Accountant::max_down_position_value() const {
    return max_down_position;
}

float Accountant::max_capital_deployed_value() const {
    return max_capital_deployed;
}

float Accountant::exposure_ratio(std::uint64_t total_duration_ns) {
    if (total_duration_ns == 0U) {
        return 0.0F;
    }

    return static_cast<float>(total_exposure_ns) /
           static_cast<float>(total_duration_ns);
}

float Accountant::equity() {
    return cash + up_cost_basis() + down_cost_basis();
}

float Accountant::return_pct(float up_price, float down_price) {
    if (initial_capital == 0.0F) {
        return 0.0F;
    }

    const float marked_equity = cash + up_quantity() * up_price +
                                down_quantity() * down_price;
    return (marked_equity - initial_capital) / initial_capital;
}

std::span<const EngineTypes::AccountingHistory> Accountant::get_history() {
    return history;
}

EngineTypes::AccountantStats Accountant::stats() {
    return EngineTypes::AccountantStats{
        .up_quatity = up_quantity(),
        .down_quantity = down_quantity(),
        .up_avg_price = up_avg_price(),
        .down_avg_price = down_avg_price(),
        .realized_pnl = realized_pnl(),
        .total_fees = total_fees(),
        .maker_fees = maker_fees,
        .taker_fees = taker_fees,
        .num_fills = static_cast<float>(num_fills),
        .cash = cash,
    };
}

std::string Accountant::summary() {
    std::ostringstream summary_stream;
    summary_stream << "cash=" << cash
                   << " trading_pnl=" << trading_pnl
                   << " settlement_pnl=" << settlement_pnl
                   << " total_fees=" << total_fees();
    return summary_stream.str();
}
