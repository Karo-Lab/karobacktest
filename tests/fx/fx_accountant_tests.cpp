#include "engines/fx/engine/accountant.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

fx::FxFill make_fill(std::string_view symbol, std::string_view client_id,
                     fx::FxOrderSide side, double price, double qty,
                     double fee, std::uint64_t ts) {
  return fx::FxFill{
      .symbol = std::string(symbol),
      .client_id = std::string(client_id),
      .side = side,
      .price = price,
      .qty = qty,
      .fee = fee,
      .ts = ts,
  };
}

fx::FxBar make_bar(std::uint64_t ts, double close) {
  return fx::FxBar{
      .datetime = ts,
      .open = close,
      .high = close,
      .low = close,
      .close = close,
      .volume = 0.0,
  };
}

void test_long_fill_reduces_cash_and_increases_position() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  accountant.record_fill(make_fill("EURUSD", "buy-1", fx::FxOrderSide::Buy,
                                   1.20, 10.0, 0.0, 1000U));

  assert(std::abs(accountant.state().position.quantity - 10.0) < 1e-9);
  assert(std::abs(accountant.cash() - (-12.0)) < 1e-9);
  assert(std::abs(accountant.realized_pnl() - 0.0) < 1e-9);
}

void test_short_fill_increases_cash_and_creates_short_exposure() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  accountant.record_fill(make_fill("EURUSD", "sell-1", fx::FxOrderSide::Sell,
                                   1.20, 10.0, 0.0, 1000U));

  assert(std::abs(accountant.state().position.quantity - (-10.0)) < 1e-9);
  assert(std::abs(accountant.cash() - 12.0) < 1e-9);
  assert(std::abs(accountant.realized_pnl() - 0.0) < 1e-9);
}

void test_closing_trade_realizes_pnl() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  accountant.record_fill(make_fill("EURUSD", "buy-1", fx::FxOrderSide::Buy,
                                   1.00, 10.0, 0.0, 1000U));
  accountant.record_fill(make_fill("EURUSD", "sell-1", fx::FxOrderSide::Sell,
                                   1.20, 10.0, 0.0, 2000U));

  assert(std::abs(accountant.state().position.quantity - 0.0) < 1e-9);
  assert(std::abs(accountant.realized_pnl() - 2.0) < 1e-9);
  assert(std::abs(accountant.cash() - 2.0) < 1e-9);
}

void test_unrealized_pnl_uses_latest_close() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  accountant.record_fill(make_fill("EURUSD", "buy-1", fx::FxOrderSide::Buy,
                                   1.00, 10.0, 0.0, 1000U));
  accountant.mark_to_market(make_bar(3000U, 1.15));

  assert(std::abs(accountant.unrealized_pnl() - 1.5) < 1e-9);
  assert(std::abs(accountant.equity() - 1.5) < 1e-9);
}

void test_short_unrealized_pnl_uses_latest_close() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  accountant.record_fill(make_fill("EURUSD", "sell-1", fx::FxOrderSide::Sell,
                                   1.20, 10.0, 0.0, 1000U));
  accountant.mark_to_market(make_bar(3000U, 1.10));

  assert(std::abs(accountant.unrealized_pnl() - 1.0) < 1e-9);
  assert(std::abs(accountant.equity() - 1.0) < 1e-9);
}

void test_fill_before_first_mark_uses_fill_price_for_equity() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  accountant.record_fill(make_fill("EURUSD", "buy-1", fx::FxOrderSide::Buy,
                                   1.25, 4.0, 0.0, 1000U));

  assert(std::abs(accountant.cash() - (-5.0)) < 1e-9);
  assert(std::abs(accountant.equity() - 0.0) < 1e-9);
}

void test_symbol_mismatch_fill_is_rejected() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  bool rejected = false;
  try {
    accountant.record_fill(make_fill("GBPUSD", "buy-1", fx::FxOrderSide::Buy,
                                     1.25, 4.0, 0.0, 1000U));
  } catch (const std::runtime_error &) {
    rejected = true;
  }

  assert(rejected);
}

void test_equity_and_fees_are_reported_correctly() {
  fx::FxAccountant accountant;
  accountant.reset("EURUSD", "M1");

  accountant.record_fill(make_fill("EURUSD", "buy-1", fx::FxOrderSide::Buy,
                                   1.00, 10.0, 0.10, 1000U));
  accountant.record_fill(make_fill("EURUSD", "sell-1", fx::FxOrderSide::Sell,
                                   1.30, 10.0, 0.20, 2000U));

  const auto result = accountant.snapshot(1000U, 2000U);

  assert(std::abs(accountant.total_fees() - 0.30) < 1e-9);
  assert(std::abs(accountant.equity() - 2.7) < 1e-9);
  assert(result.symbol == "EURUSD");
  assert(result.timeframe == "M1");
  assert(std::abs(result.realized_pnl - 3.0) < 1e-9);
  assert(std::abs(result.total_fees - 0.30) < 1e-9);
  assert(std::abs(result.total_pnl - 2.7) < 1e-9);
  assert(result.num_fills == 2U);
  assert(result.start_ts == 1000U);
  assert(result.end_ts == 2000U);
}

} // namespace

int main() {
  test_long_fill_reduces_cash_and_increases_position();
  test_short_fill_increases_cash_and_creates_short_exposure();
  test_closing_trade_realizes_pnl();
  test_unrealized_pnl_uses_latest_close();
  test_short_unrealized_pnl_uses_latest_close();
  test_fill_before_first_mark_uses_fill_price_for_equity();
  test_symbol_mismatch_fill_is_rejected();
  test_equity_and_fees_are_reported_correctly();
  return 0;
}
