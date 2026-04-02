#include "types/types.hpp"

int main() {
  PolymarketApiSchemas::Trade trade{};
  PolyBacktestApiSchemas::Level level{};
  KaroBTCoreData::MarketEvent event{};
  EpochRange epoch_range{};
  WorkerFetchPlan plan{};
  auto source = DataSource::Polybacktest;

  return static_cast<int>(source) + static_cast<int>(trade.price + level.price +
                                                      event.px +
                                                      epoch_range.end_seconds +
                                                      plan.start_epochs.size());
}
