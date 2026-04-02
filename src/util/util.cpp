#include "util/util.hpp"
#include <atomic>
#include <cstddef>
#include <thread>

namespace spsc {

template <typename T, std::size_t Capacity>
Sender<T, Capacity>::Sender(std::shared_ptr<Buffer<T, Capacity>> buf)
    : buf_(std::move(buf)),
      head_cache_(buf_ ? buf_->head_.load(std::memory_order_acquire) : 0) {}

template <typename T, std::size_t Capacity>
Sender<T, Capacity>::operator bool() const noexcept {
  return static_cast<bool>(buf_);
}

template <typename T, std::size_t Capacity>
bool Sender<T, Capacity>::try_send(const T &value)
  requires std::is_copy_assignable_v<T>
{
  if (!buf_) {
    return false;
  }

  const std::size_t tail = buf_->tail_.load(std::memory_order_relaxed);
  const std::size_t next = (tail + 1) & (Capacity - 1);

  if (next == head_cache_) {
    head_cache_ = buf_->head_.load(std::memory_order_acquire);
    if (next == head_cache_) {
      return false;
    }
  }

  buf_->buffer_[tail] = value;
  buf_->tail_.store(next, std::memory_order_release);
  return true;
}

template <typename T, std::size_t Capacity>
bool Sender<T, Capacity>::try_send(T &&value)
  requires std::is_move_assignable_v<T>
{
  if (!buf_) {
    return false;
  }

  const std::size_t tail = buf_->tail_.load(std::memory_order_relaxed);
  const std::size_t next = (tail + 1) & (Capacity - 1);

  if (next == head_cache_) {
    head_cache_ = buf_->head_.load(std::memory_order_acquire);
    if (next == head_cache_) {
      return false;
    }
  }

  buf_->buffer_[tail] = std::move(value);
  buf_->tail_.store(next, std::memory_order_release);
  return true;
}

template <typename T, std::size_t Capacity>
std::size_t Sender<T, Capacity>::write_available() const {
  if (!buf_) {
    return 0;
  }

  const std::size_t tail = buf_->tail_.load(std::memory_order_relaxed);
  const std::size_t head = buf_->head_.load(std::memory_order_acquire);
  const std::size_t used = (tail + Capacity - head) & (Capacity - 1);
  return (Capacity - 1) - used;
}

template <typename T, std::size_t Capacity>
Receiver<T, Capacity>::Receiver(std::shared_ptr<Buffer<T, Capacity>> buf)
    : buf_(std::move(buf)),
      tail_cache_(buf_ ? buf_->tail_.load(std::memory_order_acquire) : 0) {}

template <typename T, std::size_t Capacity>
Receiver<T, Capacity>::operator bool() const noexcept {
  return static_cast<bool>(buf_);
}

template <typename T, std::size_t Capacity>
std::optional<T> Receiver<T, Capacity>::try_recv()
  requires(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>)
{
  if (!buf_) {
    return std::nullopt;
  }

  const std::size_t head = buf_->head_.load(std::memory_order_relaxed);

  if (head == tail_cache_) {
    tail_cache_ = buf_->tail_.load(std::memory_order_acquire);
    if (head == tail_cache_) {
      return std::nullopt;
    }
  }

  T value = std::move(buf_->buffer_[head]);
  const std::size_t next = (head + 1) & (Capacity - 1);
  buf_->head_.store(next, std::memory_order_release);
  return value;
}

template <typename T, std::size_t Capacity>
bool Receiver<T, Capacity>::try_recv(T &out)
  requires std::is_move_assignable_v<T>
{
  if (!buf_) {
    return false;
  }

  const std::size_t head = buf_->head_.load(std::memory_order_relaxed);

  if (head == tail_cache_) {
    tail_cache_ = buf_->tail_.load(std::memory_order_acquire);
    if (head == tail_cache_) {
      return false;
    }
  }

  out = std::move(buf_->buffer_[head]);
  const std::size_t next = (head + 1) & (Capacity - 1);
  buf_->head_.store(next, std::memory_order_release);
  return true;
}

template <typename T, std::size_t Capacity>
std::size_t Receiver<T, Capacity>::read_available() const {
  if (!buf_) {
    return 0;
  }

  const std::size_t head = buf_->head_.load(std::memory_order_relaxed);
  const std::size_t tail = buf_->tail_.load(std::memory_order_acquire);

  return (tail + Capacity - head) & (Capacity - 1);
}

template <typename T, std::size_t Capacity>
std::pair<Sender<T, Capacity>, Receiver<T, Capacity>> channel() {
  auto buf = std::make_shared<Buffer<T, Capacity>>();
  return {
      Sender<T, Capacity>{buf},
      Receiver<T, Capacity>{buf},
  };
}

template class Sender<int, 8>;
template class Receiver<int, 8>;
template std::pair<Sender<int, 8>, Receiver<int, 8>> channel<int, 8>();
template class Sender<int, 4>;
template class Receiver<int, 4>;
template std::pair<Sender<int, 4>, Receiver<int, 4>> channel<int, 4>();

} // namespace spsc

namespace mpsc {

template <typename T, std::size_t Capacity> Queue<T, Capacity>::Queue() {
  for (std::size_t i = 0; i < Capacity; ++i) {
    data_[i].turn.store(0, std::memory_order_relaxed);
  }
}

template <typename T, std::size_t Capacity>
Sender<T, Capacity>::Sender(std::shared_ptr<Queue<T, Capacity>> q)
    : queue_(std::move(q)) {}

template <typename T, std::size_t Capacity>
Sender<T, Capacity>::operator bool() const noexcept {
  return static_cast<bool>(queue_);
}

template <typename T, std::size_t Capacity>
void Sender<T, Capacity>::blocking_send(T value)
  requires(std::is_move_assignable_v<T> || std::is_copy_assignable_v<T>)
{
  if (!queue_) {
    return;
  }

  const std::uint64_t ticket =
      queue_->writer_ticket.fetch_add(1, std::memory_order_relaxed);

  const std::size_t slot_index = ticket % Capacity;
  const std::uint64_t generation = ticket / Capacity;
  const std::uint64_t expected_turn = 2 * generation;

  auto &slot = queue_->data_[slot_index];

  while (slot.turn.load(std::memory_order_acquire) != expected_turn) {
    std::this_thread::yield();
  }

  slot.data = std::move(value);
  slot.turn.store(expected_turn + 1, std::memory_order_release);
}

template <typename T, std::size_t Capacity>
bool Sender<T, Capacity>::try_send(T value)
  requires(std::is_move_assignable_v<T> || std::is_copy_assignable_v<T>)
{
  if (!queue_) {
    return false;
  }
  // A try_push should not consume the logical ticket ordering of the queue,
  // since this can failed and drop the message, so read the ticket first and
  // utilize CaS
  std::uint64_t ticket = queue_->writer_ticket.load(std::memory_order_relaxed);

  while (true) {
    const std::size_t slot_index = ticket % Capacity;
    const std::uint64_t generation = ticket / Capacity;
    const std::uint64_t expected_turn = 2 * generation;

    auto &slot = queue_->data_[slot_index];

    if (slot.turn.load(std::memory_order_acquire) != expected_turn) {
      return false;
    }

    if (queue_->writer_ticket.compare_exchange_strong(
            ticket, ticket + 1, std::memory_order_relaxed,
            std::memory_order_relaxed)) {
      slot.data = std::move(value);
      slot.turn.store(expected_turn + 1, std::memory_order_release);
      return true;
    }
  }
}

template <typename T, std::size_t Capacity>
Receiver<T, Capacity>::Receiver(std::shared_ptr<Queue<T, Capacity>> q)
    : queue_(std::move(q)) {}

template <typename T, std::size_t Capacity>
Receiver<T, Capacity>::operator bool() const noexcept {
  return static_cast<bool>(queue_);
}

template <typename T, std::size_t Capacity>
std::optional<T> Receiver<T, Capacity>::try_recv()
  requires(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>)
{
  if (!queue_) {
    return std::nullopt;
  }

  const std::uint64_t ticket = queue_->reader_ticket;
  const std::size_t slot_index = ticket % Capacity;
  const std::uint64_t generation = ticket / Capacity;
  const std::uint64_t expected_turn = 2 * generation + 1;

  auto &slot = queue_->data_[slot_index];

  if (slot.turn.load(std::memory_order_acquire) != expected_turn) {
    return std::nullopt;
  }

  T out = std::move(slot.data);
  slot.turn.store(expected_turn + 1, std::memory_order_release);
  ++queue_->reader_ticket;
  return out;
}

template <typename T, std::size_t Capacity>
T Receiver<T, Capacity>::blocking_recv()
  requires(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>)
{
  const std::uint64_t ticket = queue_->reader_ticket;
  const std::size_t slot_index = ticket % Capacity;
  const std::uint64_t generation = ticket / Capacity;
  const std::uint64_t expected_turn = 2 * generation + 1;

  auto &slot = queue_->data_[slot_index];

  while (slot.turn.load(std::memory_order_acquire) != expected_turn) {
    std::this_thread::yield();
  }

  T out = std::move(slot.data);
  slot.turn.store(expected_turn + 1, std::memory_order_release);
  ++queue_->reader_ticket;
  return out;
}

template <typename T, std::size_t Capacity>
bool Receiver<T, Capacity>::try_recv(T &out)
  requires(std::is_move_assignable_v<T> || std::is_copy_assignable_v<T>)
{
  if (!queue_) {
    return false;
  }

  const std::uint64_t ticket = queue_->reader_ticket;
  const std::size_t slot_index = ticket % Capacity;
  const std::uint64_t generation = ticket / Capacity;
  const std::uint64_t expected_turn = 2 * generation + 1;

  auto &slot = queue_->data_[slot_index];

  if (slot.turn.load(std::memory_order_acquire) != expected_turn) {
    return false;
  }

  out = std::move(slot.data);
  slot.turn.store(expected_turn + 1, std::memory_order_release);
  ++queue_->reader_ticket;
  return true;
}

template <typename T, std::size_t Capacity>
std::pair<Sender<T, Capacity>, Receiver<T, Capacity>> channel() {
  auto q = std::make_shared<Queue<T, Capacity>>();
  return {
      Sender<T, Capacity>{q},
      Receiver<T, Capacity>{q},
  };
}

template struct Queue<int, 1>;
template class Sender<int, 1>;
template class Receiver<int, 1>;
template std::pair<Sender<int, 1>, Receiver<int, 1>> channel<int, 1>();
template struct Queue<int, 4>;
template class Sender<int, 4>;
template class Receiver<int, 4>;
template std::pair<Sender<int, 4>, Receiver<int, 4>> channel<int, 4>();
template struct Queue<int, 8>;
template class Sender<int, 8>;
template class Receiver<int, 8>;
template std::pair<Sender<int, 8>, Receiver<int, 8>> channel<int, 8>();

} // namespace mpsc
