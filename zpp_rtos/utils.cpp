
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
 * @file utils.cpp
 * @author Serge Ayer <serge.ayer@hefr.ch>
 *
 * @brief Helper implementation for using some zephyr RTOS utilities
 *
 * @date 2025-08-31
 * @version 1.0.0
 ***************************************************************************/

#include "zpp_include/utils.hpp"

// zephyr
#include <zephyr/kernel.h>
#include <zephyr/sys/cpu_load.h>
#include <zephyr/sys/sys_heap.h>

// std
#include <cstdlib>
#include <cstring>

// zpp_lib
#include "zpp_include/zpp_log.hpp"

ZPP_LOG_MODULE_DECLARE(zpp_rtos, CONFIG_ZPP_RTOS_LOG_LEVEL);

extern "C" {
// Zephyr defines this symbol globally
// To access it you need to define CONFIG_HEAP_MEM_POOL_SIZE=...
// This is a zephyr symbol that we need to access
// NOLINTNEXTLINE(readability-identifier-naming)
extern struct sys_heap _system_heap;
}

#if CONFIG_SYS_HEAP_RUNTIME_STATS && CONFIG_HEAP_MEM_POOL_SIZE > 0
void* operator new(size_t size) {
  return k_malloc(size);
}

void operator delete(void* ptr) noexcept {
  k_free(ptr);
}
#endif

namespace zpp_lib {

#if CONFIG_THREAD_STACK_INFO && CONFIG_THREAD_ANALYZER
static void log_thread_stack_info(const struct k_thread* thread, void* idx) {
  size_t stack_size    = thread->stack_info.size;
  size_t start_address = thread->stack_info.start;

  k_tid_t thread_id        = (k_tid_t)thread;
  size_t unused_stack_size = 0;
  auto rc                  = k_thread_stack_space_get(thread_id, &unused_stack_size);
  if (rc != 0) {
    __ASSERT(false, "k_thread_stack_space_get failed: %d", rc);
  }
  size_t used_stack_size = stack_size - unused_stack_size;

  const char* name    = k_thread_name_get(thread_id);
  uint32_t* threadIdx = static_cast<uint32_t*>(idx);
  ZPP_LOG_INF("%2d | %10p | %-15s | 0x%08x    | 0x%08x  | %4u / %-4u",
              (*threadIdx)++,
              thread_id,
              name ? name : "Unnamed",
              start_address,
              start_address + stack_size,
              used_stack_size,
              stack_size);
}

void Utils::log_threads_stack_info() {
  ZPP_LOG_INF("=== Threads Stack Info ===");
  ZPP_LOG_INF(" # |  Thread ID | Name            | Start address | End address | Stack (used/total)");
  ZPP_LOG_INF("---+------------+-----------------+---------------+-------------+-------------------");

  int idx = 0;
  k_thread_foreach(log_thread_stack_info, &idx);
  ZPP_LOG_INF("---+------------+-----------------+---------------+-------------+-----------------\n");
}
#endif

#if CONFIG_THREAD_ANALYZER
struct ThreadStatistics {
  k_tid_t thread_id                      = nullptr;
  const char* name                       = nullptr;
  int prio                               = 0;
  static constexpr uint8_t STATE_STR_LEN = 32;
  char state_str[STATE_STR_LEN]          = {0};
  size_t stack_size                      = 0;
  size_t used_stack_size                 = 0;
};

static const ThreadStatistics getThreadStatistics(const struct k_thread* thread) {
  ThreadStatistics threadStatistics;
  threadStatistics.thread_id = (k_tid_t)thread;

  k_thread_runtime_stats_t rt_stats_thread = {0};
  auto rc                                  = k_thread_runtime_stats_get(threadStatistics.thread_id, &rt_stats_thread);
  __ASSERT(rc == 0, "k_thread_runtime_stats_get failed: %d", rc);

  threadStatistics.name = k_thread_name_get(threadStatistics.thread_id);
  threadStatistics.prio = k_thread_priority_get(threadStatistics.thread_id);
  k_thread_state_str(threadStatistics.thread_id, threadStatistics.state_str, sizeof(threadStatistics.state_str));

  /* --- Detect idle thread --- */
  // By default, zephyr does not add metadata for idle thread.
  // it is always ready.
  bool is_idle = false;
  if (threadStatistics.name && strncmp(threadStatistics.name, "idle", 4) == 0) {
    is_idle = true;
  } else if (threadStatistics.prio == K_IDLE_PRIO) {
    is_idle = true;
  }

  if (is_idle) {
    std::strncpy(threadStatistics.state_str, "ready", ThreadStatistics::STATE_STR_LEN);
  }

#if CONFIG_THREAD_STACK_INFO
  threadStatistics.stack_size = thread->stack_info.size;
  size_t unused_stack_size    = 0;
  rc                          = k_thread_stack_space_get(threadStatistics.thread_id, &unused_stack_size);
  __ASSERT(rc == 0, "k_thread_stack_space_get failed: %d", rc);
  threadStatistics.used_stack_size = threadStatistics.stack_size - unused_stack_size;
#endif  // CONFIG_THREAD_STACK_INFO

  return threadStatistics;
}

static void log_thread_statistics(const struct k_thread* thread, void* idx) {
  ThreadStatistics threadStatistics = getThreadStatistics(thread);

  uint32_t* threadIdx = static_cast<uint32_t*>(idx);
  ZPP_LOG_INF("%2d | %14p | %-12s | %-9s | %4d | %4u / %-4u",
              (*threadIdx)++,
              threadStatistics.thread_id,
              threadStatistics.name ? threadStatistics.name : "Unnamed",
              threadStatistics.state_str,
              threadStatistics.prio,
              threadStatistics.used_stack_size,
              threadStatistics.stack_size);
}
#endif  // CONFIG_THREAD_ANALYZER

void Utils::log_threads_summary() {
#if CONFIG_THREAD_ANALYZER
  ZPP_LOG_INF("=== Threads Summary ===");
  ZPP_LOG_INF(" # |      Thread ID | Name         | State     | Prio | Stack (used/total)");
  ZPP_LOG_INF("---+----------------+--------------+-----------+------+-------------------");

  int idx = 0;
  k_thread_foreach(log_thread_statistics, &idx);

  ZPP_LOG_INF("---+----------------+--------------+-----------+------+-------------------\n");
#else   // CONFIG_THREAD_ANALYZER
  ZPP_LOG_WRN("Thread statistics not available (enable CONFIG_THREAD_ANALYZER)");
#endif  // CONFIG_THREAD_ANALYZER
}

#if CONFIG_SYS_HEAP_RUNTIME_STATS
void Utils::log_heap_summary() {
  struct sys_memory_stats stats;
  sys_heap_runtime_stats_get(&_system_heap, &stats);
  ZPP_LOG_INF("=== Heap Summary ===");
  ZPP_LOG_INF("\tAllocated: %u bytes", stats.allocated_bytes);
  ZPP_LOG_INF("\tFree:      %u bytes", stats.free_bytes);
  ZPP_LOG_INF("\tMax Alloc: %u bytes\n", stats.max_allocated_bytes);
  // ZPP_LOG_INF("\tBlocks:    %u", stats.blocks);
}
#endif  // CONFIG_SYS_HEAP_RUNTIME_STATS

void Utils::log_cpu_load() {
#if CONFIG_CPU_LOAD
  int load = cpu_load_get(true);
  if (load < 0) {
    ZPP_LOG_ERR("Failed to get CPU load: %d", load);
    return;
  }
  ZPP_LOG_INF("=== CPU Load Summary ===");
  ZPP_LOG_INF("\tCPU Load: %d.%d%%\n", load / 10, load % 10);
#else   // CONFIG_CPU_LOAD
  ZPP_LOG_WRN("CPU Load not available (enable CONFIG_CPU_LOAD)");
#endif  // CONFIG_CPU_LOAD
}

}  // namespace zpp_lib
