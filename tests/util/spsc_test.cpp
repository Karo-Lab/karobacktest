#include "util/util.hpp"

#include <cassert>
#include <iostream>
#include <thread>

void test_fifo_order_and_empty_state() {
  auto [tx, rx] = spsc::channel<int, 8>();

  assert(tx.try_send(10));
  assert(tx.try_send(20));

  const auto first = rx.try_recv();
  assert(first.has_value());
  assert(*first == 10);

  const auto second = rx.try_recv();
  assert(second.has_value());
  assert(*second == 20);

  assert(!rx.try_recv().has_value());
  std::cout << "test_fifo_order_and_empty_state pass" << '\n';
}

void test_try_send_reports_full_and_recovers() {
  auto [tx, rx] = spsc::channel<int, 4>();

  assert(tx.try_send(1));
  assert(tx.try_send(2));
  assert(tx.try_send(3));
  assert(!tx.try_send(4));

  const auto first = rx.try_recv();
  assert(first.has_value());
  assert(*first == 1);

  assert(tx.try_send(4));

  const auto second = rx.try_recv();
  assert(second.has_value());
  assert(*second == 2);

  const auto third = rx.try_recv();
  assert(third.has_value());
  assert(*third == 3);

  const auto fourth = rx.try_recv();
  assert(fourth.has_value());
  assert(*fourth == 4);

  assert(!rx.try_recv().has_value());
  std::cout << "test_try_send_reports_full_and_recovers pass" << '\n';
}

void test_communication_across_threads() {
  auto [tx, rx] = spsc::channel<int, 8>();
  std::optional<int> received;

  std::thread sender_thread([sender = std::move(tx)]() mutable {
    while (!sender.try_send(42)) {
      std::this_thread::yield();
    }
  });

  std::thread receiver_thread([receiver = std::move(rx), &received]() mutable {
    while (!received.has_value()) {
      received = receiver.try_recv();
      if (!received.has_value()) {
        std::this_thread::yield();
      }
    }
  });

  assert(!tx);
  assert(!rx);
  assert(!tx.try_send(7));
  assert(!rx.try_recv().has_value());

  sender_thread.join();
  receiver_thread.join();

  assert(received.has_value());
  assert(*received == 42);
  std::cout << "test_communication_across_threads pass" << '\n';
}

int main() {
  test_fifo_order_and_empty_state();
  test_try_send_reports_full_and_recovers();
  test_communication_across_threads();
  return 0;
}
