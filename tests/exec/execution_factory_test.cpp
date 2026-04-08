#include "engines/polymarket/exec/execution.hpp"

#include <cassert>
#include <iostream>

void test_create_queue_model_returns_power3_model() {
  BacktestExecutor executor(ExecutorConfig{
      .initial_capital = 0.0f,
      .taker_fee = 0.0f,
      .maker_fee = 0.0f,
      .maker_rebate = 0.0f,
      .queue_model_type = QueueModelType::POWER3,
  });

  auto model = executor.create_queue_model();

  assert(model);
  assert(dynamic_cast<ProbQueueModel<PowerProbQueueFunc3> *>(model.get()) !=
         nullptr);

  const auto queue_pos = model->new_order(5.0f);
  assert(queue_pos.front_q_qty == 5.0f);
  std::cout << "test_create_queue_model_returns_power3_model PASS" << '\n';
}

int main() {
  test_create_queue_model_returns_power3_model();
  return 0;
}
