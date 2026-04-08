#pragma once

#include "types/types.hpp"
#include <concepts>
#include <cstdint>
#include <stdexcept>
// #include <string>
#include <utility>

using QueuePos = EngineTypes::QueuePos;

enum class QueueModelType : std::uint8_t {
  RISK_ADVERSE = 0,
  POWER = 1,
  POWER2 = 2,
  POWER3 = 3,
  LOG = 4,
  LOG2 = 5
};

struct IQueueModel {
  virtual ~IQueueModel() = default;
  virtual QueuePos new_order(float total_qty_at_price) = 0;
  virtual void on_trade(QueuePos& q, float trade_qty) = 0;
  virtual void on_depth_change(QueuePos& q, float prev_qty, float new_qty) = 0;
  virtual float get_fill_qty(QueuePos& q, float lot_size = 1.0) = 0;
};

template <typename T> concept ProbFunc = requires(const T& func, float front, float back) {
    { func.prob(front, back) } -> std::convertible_to<float>;
};

template <ProbFunc Fn> class ProbQueueModel : public IQueueModel {
private:
  Fn prob_func_;

public:
  explicit ProbQueueModel(Fn &&f) : prob_func_(std::forward<Fn>(f)) {}

  QueuePos new_order(float total_qty_at_price) override;
  void on_trade(QueuePos& q, float trade_qty) override;
  void on_depth_change(QueuePos& q, float prev_qty, float new_qty) override;
  float get_fill_qty(QueuePos& q, float lot_size = 1.0) override;
};

class RiskAdverseQueueModel : public IQueueModel {
public:
  QueuePos new_order(float total_qty_at_price) override;
  void on_trade(QueuePos& q, float trade_qty) override;
  void on_depth_change(QueuePos& q, float prev_qty, float new_qty) override;
  float get_fill_qty(QueuePos& q, float lot_size = 1.0) override;
};



struct PowerProbQueueFunc final {
  float n;

  explicit PowerProbQueueFunc(float exponent = 2.0f) : n(exponent) {
    if (n <= 0.0f) {
      throw std::invalid_argument("Power exponent must be positive");
    }
  }

  [[nodiscard]] float prob(float front, float back) const noexcept;
};

struct PowerProbQueueFunc2 final {
  float n;

  explicit PowerProbQueueFunc2(float exponent = 2.0f) : n(exponent) {
    if (n <= 0.0f) {
      throw std::invalid_argument("Power exponent must be positive");
    }
  }

  [[nodiscard]] float prob(float front, float back) const noexcept;
};

struct PowerProbQueueFunc3 final {
  float n;

  explicit PowerProbQueueFunc3(float exponent = 3.0f) : n(exponent) {
    if (n <= 0.0f) {
      throw std::invalid_argument("Power exponent must be positive");
    }
  }

  [[nodiscard]] float prob(float front, float back) const noexcept;
};

struct LogProbQueueFunc {
  [[nodiscard]] float prob(float front, float back) const noexcept;
};

struct LogProbQueueFunc2 {
  [[nodiscard]] float prob(float front, float back) const noexcept;
};
