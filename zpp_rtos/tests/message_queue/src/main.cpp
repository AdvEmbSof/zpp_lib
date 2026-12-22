// Copyright 2025 Haute école d'ingénierie et d'architecture de Fribourg
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// std
#include <chrono>
#include <cstdint>
#include <cstring>

// zephyr
#include <zephyr/kernel.h>

// zpp_lib
#include "zpp_include/message_queue.hpp"
#include "zpp_include/semaphore.hpp"
#include "zpp_include/thread.hpp"
#include "zpp_include/this_thread.hpp"
#include "zpp_include/time.hpp"
#include "zpp_include/zpp_assert.hpp"
#include "zpp_include/zpp_test.hpp"

namespace {

  using namespace std::chrono_literals;

struct Reading {
  uint32_t sequence;
  int32_t value;
};

struct WaitingReader {
  zpp_lib::MessageQueue<int, 1>& queue;
  zpp_lib::Semaphore started{0, 1};
  k_tid_t thread_id = nullptr;
  int value      = 42;
  bool has_error = true;
  bool received  = true;
};

}  // namespace

ZPP_ZTEST(zpp_message_queue, test_put_get_preserves_fifo_order) {
  zpp_lib::MessageQueue<Reading, 2> queue;
  zpp_zassert_true(queue.put({1, -17}));
  zpp_zassert_true(queue.put({2, 42}));
  zpp_zassert_equal(queue.get_nbr_of_queued_messages(), 2);

  Reading reading{};
  zpp_zassert_true(queue.get(reading));
  zpp_zassert_equal(reading.sequence, 1);
  zpp_zassert_equal(reading.value, -17);
  zpp_zassert_true(queue.get(reading));
  zpp_zassert_equal(reading.sequence, 2);
  zpp_zassert_equal(reading.value, 42);
  zpp_zassert_equal(queue.get_nbr_of_queued_messages(), 0);
}

ZPP_ZTEST(zpp_message_queue, test_full_queue_rejects_nonblocking_and_timed_put) {
  zpp_lib::MessageQueue<int, 1> queue;
  auto result = queue.try_put_for(0us, 7);
  zpp_zassert_true(!result.has_error());
  zpp_zassert_true(result);

  result = queue.try_put_for(0us, 8);
  zpp_zassert_true(!result.has_error());
  zpp_zassert_true(!result);
  auto start = zpp_lib::Time::get_uptime();
  result     = queue.try_put_for(20ms, 9);
  zpp_zassert_true(!result.has_error());
  zpp_zassert_true(!result);
  zpp_zassert_true(zpp_lib::Time::get_uptime() - start >= 19ms, "Timed put returned too early");

  int value = 0;
  result    = queue.try_get_for(0us, value);
  zpp_zassert_true(!result.has_error());
  zpp_zassert_true(result);
  zpp_zassert_equal(value, 7);
}

ZPP_ZTEST(zpp_message_queue, test_empty_get_times_out_without_changing_output) {
  zpp_lib::MessageQueue<int, 1> queue;
  int value   = 42;
  auto result = queue.try_get_for(0us, value);
  zpp_zassert_true(!result.has_error());
  zpp_zassert_true(!result);
  zpp_zassert_equal(value, 42);

  auto start = zpp_lib::Time::get_uptime();
  result     = queue.try_get_for(20ms, value);
  zpp_zassert_true(!result.has_error());
  zpp_zassert_true(!result);
  zpp_zassert_equal(value, 42);
  zpp_zassert_true(zpp_lib::Time::get_uptime() - start >= 19ms, "Timed get returned too early");
}

ZPP_ZTEST(zpp_message_queue, test_cancel_unblocks_get_without_data) {
  zpp_lib::MessageQueue<int, 1> queue;
  WaitingReader reader{queue};
  zpp_lib::Thread reader_thread{zpp_lib::PreemptableThreadPriority::PriorityNormal, "ReaderThread"};
  auto res = reader_thread.start([&reader]() {
    reader.thread_id = k_current_get();
    auto res = reader.started.release();
    zpp_zassert_true(res, "Failed to release started semaphore");
    auto queue_res   = reader.queue.try_get_for(1000ms, reader.value);
    reader.has_error = queue_res.has_error();
    if (!reader.has_error) {
      reader.received = queue_res;
    }
  });
  zpp_zassert_true(res, "Failed to start reader thread");
  res = reader.started.acquire();
  zpp_zassert_true(res, "Failed to acquire started semaphore");

  // make sure that the reader thread is blocked on the queue before we cancel it
  bool waiting = false;
  auto deadline = zpp_lib::Time::get_uptime() + 250ms;
  do {
    char state[32];
    waiting = std::strstr(k_thread_state_str(reader.thread_id, state, sizeof(state)), "pending") != nullptr;
    if (!waiting) {
      zpp_lib::ThisThread::sleep_for(1ms);
    }
  } while (!waiting && zpp_lib::Time::get_uptime() < deadline);

  // the reader thread is now blocked on the queue, cancel it and check that it unblocks promptly
  auto start     = zpp_lib::Time::get_uptime();
  auto queue_res = queue.cancel();
  res            = reader_thread.join();
  auto elapsed = zpp_lib::Time::get_uptime() - start;
  zpp_zassert_true(res, "Failed to join the reader thread");
  zpp_zassert_true(waiting, "Reader did not block on the queue");
  zpp_zassert_true(!queue_res.has_error());
  zpp_zassert_true(queue_res, "Failed to cancel the queue");
  zpp_zassert_true(elapsed < 750ms, "Cancellation did not unblock the reader promptly");
  zpp_zassert_true(!reader.has_error);
  zpp_zassert_true(!reader.received);
  zpp_zassert_equal(reader.value, 42);
}

ZPP_ZTEST_SUITE(zpp_message_queue, nullptr, nullptr, nullptr, nullptr, nullptr);
