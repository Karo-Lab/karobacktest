#include "util/util.hpp"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <iostream>
#include <optional>
#include <thread>
#include <type_traits>
#include <vector>

using namespace std::chrono_literals;

void test_blocking_send_blocks_until_receiver_frees_space() {
  auto [tx, rx] = mpsc::channel<int, 1>();

  tx.blocking_send(1);

  std::atomic<bool> sender_entered{false};
  std::atomic<bool> sender_finished{false};

  std::thread sender_thread([sender = tx, &sender_entered,
                             &sender_finished]() mutable {
    sender_entered.store(true, std::memory_order_release);
    sender.blocking_send(2);
    sender_finished.store(true, std::memory_order_release);
  });

  while (!sender_entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }

  std::this_thread::sleep_for(50ms);
  assert(!sender_finished.load(std::memory_order_acquire));

  const int first = rx.blocking_recv();
  assert(first == 1);

  sender_thread.join();
  assert(sender_finished.load(std::memory_order_acquire));

  const int second = rx.blocking_recv();
  assert(second == 2);

  std::cout << "test_blocking_send_blocks_until_receiver_frees_space pass"
            << '\n';
}

void test_try_send_fails_when_full_and_drops_message() {
  auto [tx, rx] = mpsc::channel<int, 1>();

  tx.blocking_send(1);

  std::atomic<bool> try_send_result{true};
  std::thread sender_thread([sender = tx, &try_send_result]() mutable {
    try_send_result.store(sender.try_send(2), std::memory_order_release);
  });

  sender_thread.join();
  assert(!try_send_result.load(std::memory_order_acquire));

  std::optional<int> first;
  std::optional<int> second;
  std::thread receiver_thread([&receiver = rx, &first, &second]() mutable {
    first = receiver.try_recv();
    second = receiver.try_recv();
  });

  receiver_thread.join();

  assert(first.has_value());
  assert(*first == 1);
  assert(!second.has_value());

  assert(tx.try_send(3));
  const auto third = rx.try_recv();
  assert(third.has_value());
  assert(*third == 3);

  std::cout << "test_try_send_fails_when_full_and_drops_message pass" << '\n';
}

void test_receiver_is_single_owner_and_sender_is_copyable() {
  static_assert(std::is_copy_constructible_v<mpsc::Sender<int, 4>>);
  static_assert(std::is_copy_assignable_v<mpsc::Sender<int, 4>>);
  static_assert(!std::is_copy_constructible_v<mpsc::Receiver<int, 4>>);
  static_assert(!std::is_copy_assignable_v<mpsc::Receiver<int, 4>>);

  auto [tx, rx] = mpsc::channel<int, 4>();
  auto tx_copy = tx;

  std::atomic<bool> first_sent{false};
  std::atomic<bool> second_sent{false};

  std::thread first_thread([sender = std::move(tx), &first_sent]() mutable {
    sender.blocking_send(10);
    first_sent.store(true, std::memory_order_release);
  });

  std::thread second_thread(
      [sender = std::move(tx_copy), &second_sent]() mutable {
        sender.blocking_send(20);
        second_sent.store(true, std::memory_order_release);
      });

  const int first = rx.blocking_recv();
  const int second = rx.blocking_recv();

  first_thread.join();
  second_thread.join();

  assert(first_sent.load(std::memory_order_acquire));
  assert(second_sent.load(std::memory_order_acquire));
  assert((first == 10 || first == 20));
  assert((second == 10 || second == 20));
  assert(first != second);

  std::cout << "test_receiver_is_single_owner_and_sender_is_copyable pass"
            << '\n';
}

void test_multiple_sender_threads_publish_to_one_receiver() {
  constexpr int kProducerCount = 4;
  constexpr int kMessagesPerProducer = 64;
  constexpr int kTotalMessages = kProducerCount * kMessagesPerProducer;

  auto [tx, rx] = mpsc::channel<int, 8>();

  std::vector<std::thread> producer_threads;
  producer_threads.reserve(kProducerCount);

  for (int producer_id = 0; producer_id < kProducerCount; ++producer_id) {
    producer_threads.emplace_back([sender = tx, producer_id]() mutable {
      for (int i = 0; i < kMessagesPerProducer; ++i) {
        sender.blocking_send(producer_id * 1000 + i);
      }
    });
  }

  std::vector<int> received;
  received.reserve(kTotalMessages);

  std::thread receiver_thread([&receiver = rx, &received]() mutable {
    for (int i = 0; i < kTotalMessages; ++i) {
      received.push_back(receiver.blocking_recv());
    }
  });

  for (auto &producer_thread : producer_threads) {
    producer_thread.join();
  }
  receiver_thread.join();

  assert(received.size() == static_cast<std::size_t>(kTotalMessages));

  std::sort(received.begin(), received.end());
  for (int producer_id = 0; producer_id < kProducerCount; ++producer_id) {
    for (int i = 0; i < kMessagesPerProducer; ++i) {
      const int expected = producer_id * 1000 + i;
      const auto it = std::lower_bound(received.begin(), received.end(),
                                       expected);
      assert(it != received.end());
      assert(*it == expected);
    }
  }

  std::cout << "test_multiple_sender_threads_publish_to_one_receiver pass"
            << '\n';
}

int main() {
  test_blocking_send_blocks_until_receiver_frees_space();
  test_try_send_fails_when_full_and_drops_message();
  test_receiver_is_single_owner_and_sender_is_copyable();
  test_multiple_sender_threads_publish_to_one_receiver();
  return 0;
}
