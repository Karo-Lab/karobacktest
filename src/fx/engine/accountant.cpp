#include "fx/engine/accountant.hpp"

#include <algorithm>
#include <cmath>

namespace fx {
namespace {

constexpr double EPSILON = 1e-12;

bool is_zero(double value) { return std::abs(value) < EPSILON; }

} // namespace

FxAccountant::FxAccountant(double initial_cash) : cash_(initial_cash) {}

void FxAccountant::reset(double initial_cash) {
  position_ = FxPosition{};
  cash_ = initial_cash;
  realized_pnl_ = 0.0;
  total_fees_ = 0.0;
  mark_price_ = std::nullopt;
}

void FxAccountant::record_fill(const FxFill &fill) {
  if (fill.side == FxSide::Buy) {
    cash_ -= fill.price * fill.quantity;
    apply_buy(fill.price, fill.quantity);
  } else {
    cash_ += fill.price * fill.quantity;
    apply_sell(fill.price, fill.quantity);
  }

  cash_ -= fill.fee;
  total_fees_ += fill.fee;
}

void FxAccountant::mark_to_market(double price) { mark_price_ = price; }

const FxPosition &FxAccountant::position() const { return position_; }

double FxAccountant::cash() const { return cash_; }

double FxAccountant::realized_pnl() const { return realized_pnl_; }

double FxAccountant::unrealized_pnl() const {
  if (!mark_price_ || is_zero(position_.quantity)) {
    return 0.0;
  }

  return (*mark_price_ - position_.average_price) * position_.quantity;
}

double FxAccountant::total_fees() const { return total_fees_; }

double FxAccountant::equity() const {
  if (!mark_price_) {
    return cash_;
  }

  return cash_ + position_.quantity * *mark_price_;
}

void FxAccountant::apply_buy(double price, double quantity) {
  if (quantity <= 0.0) {
    return;
  }

  if (position_.quantity < 0.0) {
    const double cover_quantity = std::min(quantity, -position_.quantity);
    realized_pnl_ += (position_.average_price - price) * cover_quantity;
    position_.quantity += cover_quantity;
    quantity -= cover_quantity;

    if (is_zero(position_.quantity)) {
      position_.quantity = 0.0;
      position_.average_price = 0.0;
    }
  }

  if (quantity <= 0.0) {
    return;
  }

  if (position_.quantity > 0.0) {
    const double total_quantity = position_.quantity + quantity;
    position_.average_price =
        ((position_.average_price * position_.quantity) + (price * quantity)) /
        total_quantity;
    position_.quantity = total_quantity;
    return;
  }

  position_.quantity = quantity;
  position_.average_price = price;
}

void FxAccountant::apply_sell(double price, double quantity) {
  if (quantity <= 0.0) {
    return;
  }

  if (position_.quantity > 0.0) {
    const double close_quantity = std::min(quantity, position_.quantity);
    realized_pnl_ += (price - position_.average_price) * close_quantity;
    position_.quantity -= close_quantity;
    quantity -= close_quantity;

    if (is_zero(position_.quantity)) {
      position_.quantity = 0.0;
      position_.average_price = 0.0;
    }
  }

  if (quantity <= 0.0) {
    return;
  }

  if (position_.quantity < 0.0) {
    const double existing_short = -position_.quantity;
    const double total_quantity = existing_short + quantity;
    position_.average_price =
        ((position_.average_price * existing_short) + (price * quantity)) /
        total_quantity;
    position_.quantity = -total_quantity;
    return;
  }

  position_.quantity = -quantity;
  position_.average_price = price;
}

} // namespace fx
