/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/analytics/storage.h>
#include <pbl/kernel/build_id.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/build_id.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(analytics, CONFIG_ANALYTICS_LOG_LEVEL);

#define HEARTBEAT_PERIOD_SEC     3600
#define ANALYTICS_STRING_MAX_LEN 64

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);
PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_storage, analytics_st);

#define HEARTBEAT_RECORD_VERSION 3

/* Heartbeat record, packed */
struct PBL_PACKED native_heartbeat_record {
  uint8_t version;
  uint64_t timestamp;
  uint8_t build_id[BUILD_ID_EXPECTED_LEN];
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key) uint32_t metric_##key;
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)   int32_t metric_##key;
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale) \
  uint32_t metric_##key;                                        \
  uint16_t metric_##key##_scale;
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale) \
  int32_t metric_##key;                                       \
  uint16_t metric_##key##_scale;
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)       uint32_t metric_##key;
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len) char metric_##key[(len) + 1];
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
};

/* The record is logged as a raw byte blob, so it must have no padding. */
static_assert(sizeof(struct native_heartbeat_record) ==
                  sizeof(uint8_t) + sizeof(uint64_t) + BUILD_ID_EXPECTED_LEN
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)               +sizeof(uint32_t)
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)                 +sizeof(int32_t)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale) +sizeof(uint32_t) + sizeof(uint16_t)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)   +sizeof(int32_t) + sizeof(uint16_t)
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)                  +sizeof(uint32_t)
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len)            +((len) + 1)
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
              ,
              "native_heartbeat_record must be packed (no padding)");

/* Type-specific internal index enums (dense, no gaps) */

enum integer_index {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)               INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)                 INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale) INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)   INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len)
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
  INTEGER_COUNT,
};

enum timer_index {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key) TIMER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len)
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
  TIMER_COUNT,
};

enum string_index {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len) STRING_IDX_##key,
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
  STRING_COUNT,
};

/* Mapping tables: global key enum -> type-specific index (-1 if N/A) */

static const int8_t s_key_to_integer[] = {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)               INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)                 INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale) INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)   INTEGER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)                  -1,
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len)            -1,
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
};

static const int8_t s_key_to_timer[] = {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)               -1,
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)                 -1,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale) -1,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)   -1,
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)                  TIMER_IDX_##key,
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len)            -1,
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
};

static const int8_t s_key_to_string[] = {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)               -1,
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)                 -1,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale) -1,
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)   -1,
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)                  -1,
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len)            STRING_IDX_##key,
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
};

/* Type-specific storage */

static int32_t s_integer_values[INTEGER_COUNT];

static struct {
  uint32_t value_ms;
  bool running;
  uint64_t start_ticks;
} s_timers[TIMER_COUNT];

/* Per-string dedicated buffers (sized to declared length) */
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len) static char s_string_##key[(len) + 1];
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING

/* String pointer and length lookup tables */

static char *const s_string_ptrs[] = {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len) s_string_##key,
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
};

static const uint8_t s_string_lens[] = {
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key)
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len) (len),
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING
};

static PBL_MUTEX_DEFINE(s_mutex);
static void prv_heartbeat_timer_cb(struct pbl_work *work);

static PBL_DELAYED_WORK_DEFINE(s_heartbeat_timer, prv_heartbeat_timer_cb);

static void prv_record_metrics(struct native_heartbeat_record *record, bool reset) {
  uint32_t timer_value_ms[TIMER_COUNT];

  memset(record, 0, sizeof(*record));

  record->version = HEARTBEAT_RECORD_VERSION;
  record->timestamp = pbl_realtime();
  size_t build_id_len;
  const uint8_t *build_id = pbl_build_id_get(&build_id_len);
  memcpy(record->build_id, build_id, PBL_MIN(sizeof(record->build_id), build_id_len));

  uint64_t now = pbl_uptime_ticks();
  for (size_t i = 0; i < TIMER_COUNT; i++) {
    timer_value_ms[i] = s_timers[i].value_ms;
    if (s_timers[i].running) {
      uint64_t elapsed = now - s_timers[i].start_ticks;
      timer_value_ms[i] += (elapsed * 1000) / PBL_TICK_HZ;
      if (reset) {
        s_timers[i].value_ms = timer_value_ms[i];
        s_timers[i].start_ticks = now;
      }
    }
  }

  /* Build heartbeat record from type-specific storage */
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key) \
  record->metric_##key = (uint32_t)s_integer_values[INTEGER_IDX_##key];
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key) \
  record->metric_##key = s_integer_values[INTEGER_IDX_##key];
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale)         \
  record->metric_##key = (uint32_t)s_integer_values[INTEGER_IDX_##key]; \
  record->metric_##key##_scale = (scale);
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale) \
  record->metric_##key = s_integer_values[INTEGER_IDX_##key]; \
  record->metric_##key##_scale = (scale);
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key) \
  record->metric_##key = timer_value_ms[TIMER_IDX_##key];
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len)    \
  strncpy(record->metric_##key, s_string_##key, (len)); \
  record->metric_##key[(len)] = '\0';
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING

  if (reset) {
    /* Reset storage for next heartbeat period, keeping running timers active */
    memset(s_integer_values, 0, sizeof(s_integer_values));
    for (size_t i = 0; i < TIMER_COUNT; i++) {
      s_timers[i].value_ms = 0;
    }
    for (size_t i = 0; i < STRING_COUNT; i++) {
      s_string_ptrs[i][0] = '\0';
    }
  }
}

static void prv_collect_kernel_heap_stats(void) {
  struct pbl_heap *heap = pbl_malloc_heap();
  size_t total_size = pbl_heap_size(heap);
  size_t headroom = pbl_heap_min_headroom(heap);
  uint32_t headroom_pct = (total_size > 0) ? (headroom * 100) / total_size : 0;
  PBL_ANALYTICS_SET_UNSIGNED(memory_pct_max, headroom_pct);

  // Peak usage alone hides fragmentation
  unsigned int used, free_bytes, max_free;
  pbl_heap_stats(heap, &used, &free_bytes, &max_free);
  uint32_t largest_free_pct = (total_size > 0) ? ((uint32_t)max_free * 100) / total_size : 0;
  PBL_ANALYTICS_SET_UNSIGNED(memory_largest_free_pct, largest_free_pct);

  // Restart the peak so heavy periods stand out
  pbl_heap_reset_high_water_mark(heap);
}

static void prv_heartbeat(void) {
  struct native_heartbeat_record record;

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  prv_record_metrics(&record, true);
  pbl_mutex_unlock(&s_mutex);

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_storage, analytics_st, st) {
    int ret = st->store(&record, sizeof(record));
    if (ret < 0) {
      PBL_LOG_WRN("Storage %s failed: %d", st->name, ret);
    }
  }
}

static void prv_heartbeat_sys_work_cb(void *data) {
  PBL_ANALYTICS_SET_UNSIGNED(uptime_s, (uint32_t)(pbl_uptime_ms() / 1000U));

  prv_collect_kernel_heap_stats();

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_collector, analytics, c) {
    c->collect();
  }

  prv_heartbeat();
}

static void prv_heartbeat_timer_cb(struct pbl_work *work) {
  pbl_sys_work_call(prv_heartbeat_sys_work_cb, nullptr);
  pbl_delayed_work_schedule_next(&s_heartbeat_timer, pbl_ms_to_ticks(HEARTBEAT_PERIOD_SEC * 1000));
}

static void prv_storage_init_sys_work_cb(void *data) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_storage, analytics_st, st) {
    if (st->init != nullptr) {
      int ret = st->init(sizeof(struct native_heartbeat_record));
      if (ret < 0) {
        PBL_LOG_WRN("Storage %s init failed: %d", st->name, ret);
      }
    }
  }
}

void pbl_analytics_init(void) {
  if (!pbl_sys_work_call(prv_storage_init_sys_work_cb, nullptr)) {
    PBL_LOG_ERR("Storage init not queued");
  }

  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_heartbeat_timer,
                              PBL_MSEC(HEARTBEAT_PERIOD_SEC * 1000));
}

// Apps pass `key` straight through, and it indexes fixed-size kernel tables
// (`s_key_to_integer[]`, `s_string_ptrs[]`, ...). An out-of-range key would
// turn set_string into an arbitrary kernel write, so bound it once here.
static bool prv_key_in_range(enum pbl_analytics_key key) {
  return ((unsigned)key < PBL_ANALYTICS_KEY_COUNT);
}

PBL_SYSCALL(void, sys_pbl_analytics_set_signed, (VAL, enum pbl_analytics_key, key),
            (VAL, int32_t, signed_value)) {
  if (!prv_key_in_range(key)) {
    return;
  }

  int8_t idx = s_key_to_integer[key];
  if (idx < 0) {
    return;
  }
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  s_integer_values[idx] = signed_value;
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_set_unsigned, (VAL, enum pbl_analytics_key, key),
            (VAL, uint32_t, unsigned_value)) {
  if (!prv_key_in_range(key)) {
    return;
  }

  int8_t idx = s_key_to_integer[key];
  if (idx < 0) {
    return;
  }
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  s_integer_values[idx] = (int32_t)unsigned_value;
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_set_string, (VAL, enum pbl_analytics_key, key),
            (STRN, const char *, value, ANALYTICS_STRING_MAX_LEN)) {
  if (!prv_key_in_range(key)) {
    return;
  }

  int8_t idx = s_key_to_string[key];
  if (idx < 0) {
    return;
  }
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  strncpy(s_string_ptrs[idx], value, s_string_lens[idx]);
  s_string_ptrs[idx][s_string_lens[idx]] = '\0';
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_timer_start, (VAL, enum pbl_analytics_key, key)) {
  if (!prv_key_in_range(key)) {
    return;
  }

  int8_t idx = s_key_to_timer[key];
  if (idx < 0) {
    return;
  }
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (!s_timers[idx].running) {
    s_timers[idx].running = true;
    s_timers[idx].start_ticks = pbl_uptime_ticks();
  }
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_timer_stop, (VAL, enum pbl_analytics_key, key)) {
  if (!prv_key_in_range(key)) {
    return;
  }

  int8_t idx = s_key_to_timer[key];
  if (idx < 0) {
    return;
  }
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (s_timers[idx].running) {
    uint64_t elapsed = pbl_uptime_ticks() - s_timers[idx].start_ticks;
    s_timers[idx].value_ms += (int32_t)((elapsed * 1000) / PBL_TICK_HZ);
    s_timers[idx].running = false;
  }
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_add, (VAL, enum pbl_analytics_key, key),
            (VAL, int32_t, amount)) {
  if (!prv_key_in_range(key)) {
    return;
  }

  int8_t idx = s_key_to_integer[key];
  if (idx < 0) {
    return;
  }
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  s_integer_values[idx] += amount;
  pbl_mutex_unlock(&s_mutex);
}

#ifdef CONFIG_SHELL
#include <pbl/shell/shell.h>

static int prv_cmd_heartbeat(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_sys_work_call(prv_heartbeat_sys_work_cb, nullptr);
  return 0;
}

static int prv_cmd_metrics(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct native_heartbeat_record record;

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  prv_record_metrics(&record, false);
  pbl_mutex_unlock(&s_mutex);

#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key) \
  pbl_shell_print(sh, PBL_STRINGIFY(key) "=%" PRIu32, record.metric_##key);
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key) \
  pbl_shell_print(sh, PBL_STRINGIFY(key) "=%" PRId32, record.metric_##key);
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key, scale)                                  \
  pbl_shell_print(sh, PBL_STRINGIFY(key) "=%" PRIu32 ".%" PRIu32, record.metric_##key / (scale), \
                  record.metric_##key - (record.metric_##key / (scale)) * (scale));
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key, scale)                                    \
  pbl_shell_print(sh, PBL_STRINGIFY(key) "=%" PRId32 ".%" PRIu32, record.metric_##key / (scale), \
                  (uint32_t)(record.metric_##key - (record.metric_##key / (scale)) * (scale)));
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key) \
  pbl_shell_print(sh, PBL_STRINGIFY(key) "=%" PRId32 " ms", record.metric_##key);
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key, len) \
  pbl_shell_print(sh, PBL_STRINGIFY(key) "=%s", record.metric_##key);
#include <pbl/analytics/analytics.def>
#undef PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED
#undef PBL_ANALYTICS_METRIC_DEFINE_TIMER
#undef PBL_ANALYTICS_METRIC_DEFINE_STRING

  return 0;
}

PBL_SHELL_SUBCMD_SET_CREATE(sub_analytics);
PBL_SHELL_CMD_REGISTER(analytics, sub_analytics, "Analytics", nullptr);
PBL_SHELL_SUBCMD_ADD(sub_analytics, heartbeat, nullptr, "Collect a heartbeat now",
                     prv_cmd_heartbeat, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_analytics, metrics, nullptr, "Dump the current metrics", prv_cmd_metrics,
                     0, 0);
#endif
