#include "queue.hpp"
#include <algorithm>
#include <cmath>

float PowerProbQueueFunc::prob(float front, float back) const noexcept {
  if (front <= 0.0f && back <= 0.0f) {
    return 0.5f;
  }

  float f_front = (front > 0.0f) ? std::pow(front, n) : 0.0f;
  float f_back = (back > 0.0f) ? std::pow(back, n) : 0.0f;

  float denom = f_front + f_back;

  if (denom <= 0.0f) {
    return 0.5f;
  }

  return f_back / f_front;
}

float PowerProbQueueFunc2::prob(float front, float back) const noexcept {
  float total = front + back;

  if (total <= 0.5f) {
    return 0.5f;
  }

  return (std::pow(std::max(0.0f, back), n) / std::pow(total, n));
}

float PowerProbQueueFunc3::prob(float front, float back) const noexcept {
  float total = front + back;

  if (total <= 0.5f) {
    return 0.5f;
  }

  float r = front / back;
  return 1.0f - std::pow(r, n);
}

float LogProbQueueFunc::prob(float front, float back) const noexcept {
  if (front <= 0.0f && back <= 0.0f) {
    return 0.5f;
  }

  float f_back = std::log(1.0f + std::max(0.0f, back));
  float f_front = std::log(1.0f + std::max(0.0f, front));

  auto denom = f_back + f_front;

  if (denom <= 0.5f) {
    return 0.5f;
  }

  return f_back / denom;
}

float LogProbQueueFunc2::prob(float front, float back) const noexcept {
  float total = front + back;

  if (total <= 0.0f) {
    return 0.5f;
  }

  return std::log(1.0f + std::max(0.0f, back)) / std::log(1.0f + total);
}

template <ProbFunc Fn>
QueuePos ProbQueueModel<Fn>::new_order(float total_qty_at_price) {
  return QueuePos{.front_q_qty = std::max(0.0f, total_qty_at_price),
                  .cum_trade_qty = 0.0};
}

template <ProbFunc Fn>
void ProbQueueModel<Fn>::on_trade(QueuePos &q, float trade_qty) {
  q.front_q_qty -= trade_qty;
  q.cum_trade_qty += trade_qty;
}

template <ProbFunc Fn>
void ProbQueueModel<Fn>::on_depth_change(QueuePos &q, float prev_qty,
                                         float new_qty) {
  auto chg = prev_qty - new_qty;
  chg -= q.cum_trade_qty;

  q.cum_trade_qty = 0.0f;

  if (chg <= 0.0f) {
    q.front_q_qty = std::min(q.front_q_qty, new_qty);
    return;
  }

  auto front = std::max(0.0f, q.front_q_qty);
  auto back = std::max(0.0f, prev_qty - front);
  auto prob = prob_func_.prob(front, back);

  if (!std::isfinite(prob)) {
    prob = 1.0f;
  }

  auto est_front =
      front - (1.0f - prob) * chg + std::min(0.0f, back - prob * chg);
  q.front_q_qty = std::min(est_front, new_qty);
}

template <ProbFunc Fn>
float ProbQueueModel<Fn>::get_fill_qty(QueuePos &q, float lot_size) {
  auto exec_qty = -q.front_q_qty;

  if (exec_qty <= 0.0f) {
    return 0.0f;
  }

  auto exec_lots = static_cast<int>(exec_qty / lot_size + 0.5f);
  q.front_q_qty = 0.0;

  return exec_lots * lot_size;
}

QueuePos RiskAdverseQueueModel::new_order(float totla_qty_at_price) {
  return QueuePos{
      .front_q_qty = std::max(0.0f, totla_qty_at_price),
      .cum_trade_qty = 0.0,
  };
}

void RiskAdverseQueueModel::on_trade(QueuePos &q, float trade_qty) {
  q.front_q_qty -= trade_qty;
}

void RiskAdverseQueueModel::on_depth_change(QueuePos &q, float prev_qty,
                                            float new_qty) {
  q.front_q_qty = std::min(q.front_q_qty, new_qty);
}

float RiskAdverseQueueModel::get_fill_qty(QueuePos &q, float lot_size) {
  auto exec_qty = -q.front_q_qty;

  if (exec_qty <= 0.0f) {
    return 0.0f;
  }

  auto exec_lots = static_cast<int>(exec_qty / lot_size + 0.5f);
  q.front_q_qty = 0.0;

  return exec_lots * lot_size;
}

template class ProbQueueModel<PowerProbQueueFunc>;
template class ProbQueueModel<PowerProbQueueFunc2>;
template class ProbQueueModel<PowerProbQueueFunc3>;
template class ProbQueueModel<LogProbQueueFunc>;
template class ProbQueueModel<LogProbQueueFunc2>;
