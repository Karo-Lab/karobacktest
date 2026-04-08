#include "fx/engine/accountant.hpp"

#include <cassert>
#include <cmath>

namespace {

constexpr double EPSILON = 1e-9;

bool almost_equal(double lhs, double rhs) {
  return std::abs(lhs - rhs) < EPSILON;
}

void test_long_fill_reduces_cash_and_increases_position() {
  fx::FxAccountant accountant(1'000.0);

  accountant.record_fill(fx::FxFill{
      .side = fx::FxSide::Buy,
      .price = 1.20,
      .quantity = 100.0,
      .fee = 2.0,
  });

  assert(almost_equal(accountant.cash(), 878.0));
  assert(almost_equal(accountant.position().quantity, 100.0));
  assert(almost_equal(accountant.position().average_price, 1.20));
  assert(almost_equal(accountant.total_fees(), 2.0));
}

void test_short_fill_increases_cash_and_creates_short_exposure() {
  fx::FxAccountant accountant(1'000.0);

  accountant.record_fill(fx::FxFill{
      .side = fx::FxSide::Sell,
      .price = 1.30,
      .quantity = 50.0,
      .fee = 1.0,
  });

  assert(almost_equal(accountant.cash(), 1'064.0));
  assert(almost_equal(accountant.position().quantity, -50.0));
  assert(almost_equal(accountant.position().average_price, 1.30));
  assert(almost_equal(accountant.total_fees(), 1.0));
}

void test_closing_trade_realizes_pnl() {
  fx::FxAccountant accountant(1'000.0);

  accountant.record_fill(fx::FxFill{
      .side = fx::FxSide::Buy,
      .price = 1.20,
      .quantity = 100.0,
  });
  accountant.record_fill(fx::FxFill{
      .side = fx::FxSide::Sell,
      .price = 1.25,
      .quantity = 100.0,
  });

  assert(almost_equal(accountant.position().quantity, 0.0));
  assert(almost_equal(accountant.realized_pnl(), 5.0));
  assert(almost_equal(accountant.cash(), 1'005.0));
}

void test_unrealized_pnl_uses_latest_mark_price() {
  fx::FxAccountant accountant(1'000.0);

  accountant.record_fill(fx::FxFill{
      .side = fx::FxSide::Buy,
      .price = 1.20,
      .quantity = 100.0,
  });
  accountant.mark_to_market(1.23);

  assert(almost_equal(accountant.unrealized_pnl(), 3.0));
}

void test_equity_includes_mark_to_market_and_fees() {
  fx::FxAccountant accountant(1'000.0);

  accountant.record_fill(fx::FxFill{
      .side = fx::FxSide::Sell,
      .price = 1.30,
      .quantity = 50.0,
      .fee = 1.0,
  });
  accountant.mark_to_market(1.20);

  assert(almost_equal(accountant.unrealized_pnl(), 5.0));
  assert(almost_equal(accountant.equity(), 1'004.0));
}

} // namespace

int main() {
  test_long_fill_reduces_cash_and_increases_position();
  test_short_fill_increases_cash_and_creates_short_exposure();
  test_closing_trade_realizes_pnl();
  test_unrealized_pnl_uses_latest_mark_price();
  test_equity_includes_mark_to_market_and_fees();
  return 0;
}
