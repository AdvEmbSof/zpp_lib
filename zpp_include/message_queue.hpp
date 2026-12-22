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

/****************************************************************************
 * @file message_queue.hpp
 * @author Serge Ayer <serge.ayer@hefr.ch>
 *
 * @brief CPP class declaration/implementation wrapping zephyr OS message_queue
 *
 * @date 2025-08-31
 * @version 1.0.0
 ***************************************************************************/

#pragma once

// zephyr
#include <zephyr/kernel.h>
#include <zephyr/sys/clock.h>

// std
#include <chrono>

// zpp_lib
#include "zpp_include/clock.hpp"
#include "zpp_include/non_copyable.hpp"
#include "zpp_include/zephyr_result.hpp"
#include "zpp_include/zpp_assert.hpp"

namespace zpp_lib {

#if CONFIG_USERSPACE
extern uint8_t gMsgqInstanceCount;
extern struct k_msgq ZPP_MESSAGE_QUEUE_ARRAY[CONFIG_ZPP_MSGQ_POOL_SIZE];
#endif  // CONFIG_USERSPACE

template <typename T, uint32_t QueueSize> class MessageQueue final : private NonCopyable {
public:
#if CONFIG_USERSPACE
  explicit MessageQueue(char* msgqBuffer) {
    // kernel objects are allocated statically
    __ASSERT(
        gMsgqInstanceCount < CONFIG_ZPP_MSGQ_POOL_SIZE, "Too many message queues created (pool size is %d)", CONFIG_ZPP_MSGQ_POOL_SIZE);

    // update the thread instance count
    k_msgq_init(&ZPP_MESSAGE_QUEUE_ARRAY[gMsgqInstanceCount], msgqBuffer, sizeof(MessageData), QueueSize);
    _p_msgq = &ZPP_MESSAGE_QUEUE_ARRAY[gMsgqInstanceCount];
    gMsgqInstanceCount++;
#else   // CONFIG_USERSPACE
  MessageQueue() : _p_msgq(&_msgq) {
    k_msgq_init(&_msgq, _msgq_buffer, sizeof(MessageData), QueueSize);
#endif  // // CONFIG_USERSPACE
  }

  [[nodiscard]] ZephyrBoolResult try_put_for(const std::chrono::microseconds& timeout, const T& data) {
    MessageData msg_data{MessageData::Kind::Data, data};
    auto k_timeout = microseconds_to_ticks(timeout);
    auto ret       = k_msgq_put(_p_msgq, &msg_data, k_timeout);
    ZephyrBoolResult res;
    if ((K_TIMEOUT_EQ(k_timeout, K_NO_WAIT) && ret == -ENOMSG) || (!K_TIMEOUT_EQ(k_timeout, K_NO_WAIT) && ret == -EAGAIN)) {
      // timeout -> return false without error
      res.assign_value(false);
    } else if (ret != 0) {
      // other failure -> return false with error
      ZPP_ASSERT(false, "Cannot put message: %d (timeout is %lld msecs)", ret, timeout.count());
      res.assign_value(false);
      res.assign_error(zephyr_to_zpp_error_code(ret));
    }
    return res;
  }
  
  [[nodiscard]] ZephyrBoolResult put(const T& data) {
    return try_put_for(std::chrono::microseconds::max(), data);
  }
  
  [[nodiscard]] ZephyrBoolResult try_get_for(const std::chrono::microseconds& timeout, T& data) {
    MessageData msg_data;
    k_timeout_t k_timeout = microseconds_to_ticks(timeout);
    auto ret              = k_msgq_get(_p_msgq, &msg_data, k_timeout);
    ZephyrBoolResult res;
    if ((K_TIMEOUT_EQ(k_timeout, K_NO_WAIT) && ret == -ENOMSG) || (!K_TIMEOUT_EQ(k_timeout, K_NO_WAIT) && ret == -EAGAIN)) {
      // timeout -> return false without error
      res.assign_value(false);
    } else if (ret != 0) {
      // other failure -> return false with error
      ZPP_ASSERT(false, "Cannot get message: %d (timeout is %lld msecs)", ret, timeout.count());
      res.assign_value(false);
      res.assign_error(zephyr_to_zpp_error_code(ret));
    }
    else if (msg_data.kind == MessageData::Kind::Cancel) {
      // cancellation -> return false without error
      res.assign_value(false);
    } 
    else {
      data = std::move(msg_data.data);
      res.assign_value(true);
    }
    return res;
  }

  [[nodiscard]] ZephyrBoolResult get(T& data) {
    return try_get_for(std::chrono::microseconds::max(), data);
  }

  uint32_t get_nbr_of_queued_messages() {
    return k_msgq_num_used_get(_p_msgq);
  }

   [[nodiscard]] ZephyrBoolResult cancel() {
    MessageData msg_data{MessageData::Kind::Cancel, T{}};
    auto ret = k_msgq_put(_p_msgq, &msg_data, K_NO_WAIT);
    ZephyrBoolResult res;
    if (ret != 0) {
      // failure -> return false with error
      ZPP_ASSERT(false, "Cannot cancel message queue: %d", ret);
      res.assign_value(false);
      res.assign_error(zephyr_to_zpp_error_code(ret));
    } else {
      res.assign_value(true);
    }
    return res;
   }

#if CONFIGERSPACE
  void grant_access(k_tid_t tid) {
    k_object_access_grant(_p_msgq, tid);
  }
#endif  // CONFIG_USERSPACE

private:
  // encapsulate T into a struct with a kind tag allowing cancellation of the message queue get operation
  struct MessageData {
    enum class Kind : uint8_t { Data, Cancel } kind;
    T data;
  };
#if CONFIG_USERSPACE
#else   // CONFIG_USERSPACE
  struct k_msgq _msgq = {};
  // We need to provide a buffer for the message queue.
  // Allocation is done statically to avoid dynamic allocation in user space, which is acceptable.
  // NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,-warnings-as-errors) --- zephyr requires
  alignas(alignof(struct MessageData)) 
  char _msgq_buffer[sizeof(MessageData) * QueueSize] = {};
#endif  // CONFIG_USERSPACE
  struct k_msgq* _p_msgq = nullptr;
};  // NOLINT(readability/braces)

}  // namespace zpp_lib
