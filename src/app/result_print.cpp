#include "app/result_print.hpp"

#include "types/types.hpp"

#include <ostream>

namespace app {

void print_polymarket_result(std::ostream &out,
                             const EngineTypes::BacktestResult &result) {
  out << "slug=" << result.slug << '\n';
  out << "outcome=" << result.outcome << '\n';
  out << "orders_submitted=" << result.orders_submitted << '\n';
  out << "orders_filled=" << result.orders_filled << '\n';
  out << "num_trades=" << result.num_trades << '\n';
  out << "total_pnl=" << result.total_pnl << '\n';
  out << "net_pnl=" << result._net_pnl << '\n';
}

} // namespace app
