#include "execution.hpp"

#include <string>
#include <utility>

std::unique_ptr<IQueueModel> BacktestExecutor::create_queue_model() const {
  switch (executor_config.queue_model_type) {
  case QueueModelType::RISK_ADVERSE:
    return std::make_unique<RiskAdverseQueueModel>();
  case QueueModelType::POWER:
    return std::make_unique<ProbQueueModel<PowerProbQueueFunc>>(
        PowerProbQueueFunc{});
  case QueueModelType::POWER2:
    return std::make_unique<ProbQueueModel<PowerProbQueueFunc2>>(
        PowerProbQueueFunc2{});
  case QueueModelType::POWER3:
    return std::make_unique<ProbQueueModel<PowerProbQueueFunc3>>(
        PowerProbQueueFunc3{});
  case QueueModelType::LOG:
    return std::make_unique<ProbQueueModel<LogProbQueueFunc>>(
        LogProbQueueFunc{});
  case QueueModelType::LOG2:
    return std::make_unique<ProbQueueModel<LogProbQueueFunc2>>(
        LogProbQueueFunc2{});
  default:
    return nullptr;
  }
}

BacktestResult BacktestExecutor::execute(std::string slug,
                                         feed::BacktestFeedSession &session,
                                         std::int8_t win_outcome) {
  simulator.reset(slug);

  if (!strategy) {
    BacktestResult result;
    result.slug = std::move(slug);
    result.outcome = win_outcome == UP_TOKEN ? "UP" : "DOWN";
    return result;
  }

  reset_strategy();
  return simulator.run_with_settlement(session, *strategy,
                                       win_outcome == UP_TOKEN);
}

BacktestResult BacktestExecutor::extract_result(const std::string &slug,
                                                std::int8_t win_outcome) {
  BacktestResult result;
  result.slug = slug;
  result.outcome = win_outcome == UP_TOKEN ? "UP" : "DOWN";
  return result;
}

void BacktestExecutor::reset_strategy() {
  if (strategy) {
    strategy->reset();
  }
}
