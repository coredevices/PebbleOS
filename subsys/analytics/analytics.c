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
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(analytics, CONFIG_ANALYTICS_LOG_LEVEL);

#define HEARTBEAT_PERIOD_SEC     3600
#define ANALYTICS_STRING_MAX_LEN 64

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_collector, analytics);
PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_storage, analytics_st);

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_analytics_metric, analytics_m);

#define HEARTBEAT_RECORD_VERSION 4
#define HEARTBEAT_HEADER_LEN     (sizeof(uint8_t) + sizeof(uint64_t) + BUILD_ID_EXPECTED_LEN)

#if !UNITTEST && !defined(PBL_NO_LINKER_SCRIPT)
static const char s_schema_version[] PBL_USED PBL_ALIGNED(1)
    PBL_SECTION_IMPL(".analytics_schema_version") = PBL_STRINGIFY(HEARTBEAT_RECORD_VERSION);
#endif

PRV_ANALYTICS_RECORD_SPACE(heartbeat_header, HEARTBEAT_HEADER_LEN)

#if UNITTEST || defined(PBL_NO_LINKER_SCRIPT)
#ifdef __APPLE__
extern uint8_t s_record_start[] __asm("section$start$__DATA$analytics_rec");
extern uint8_t s_record_end[] __asm("section$end$__DATA$analytics_rec");
#else
extern uint8_t __start_analytics_rec[] PBL_WEAK;
extern uint8_t __stop_analytics_rec[] PBL_WEAK;
#define s_record_start __start_analytics_rec
#define s_record_end   __stop_analytics_rec
#endif
#else
extern uint8_t __analytics_rec_start[];
extern uint8_t __analytics_rec_end[];
#define s_record_start __analytics_rec_start
#define s_record_end   __analytics_rec_end
#endif

PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(memory_pct_max);
PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(memory_largest_free_pct);
PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(uptime_s);

static PBL_MUTEX_DEFINE(s_mutex);

static void prv_heartbeat_timer_cb(struct pbl_work *work);

static PBL_DELAYED_WORK_DEFINE(s_heartbeat_timer, prv_heartbeat_timer_cb);

static size_t prv_metric_len(const struct pbl_analytics_metric *m) {
  switch (m->type) {
    case PBL_ANALYTICS_TYPE_SCALED_UNSIGNED:
    case PBL_ANALYTICS_TYPE_SCALED_SIGNED:
      return sizeof(int32_t) + sizeof(uint16_t);
    case PBL_ANALYTICS_TYPE_STRING:
      return m->len + 1U;
    default:
      return sizeof(int32_t);
  }
}

static size_t prv_record_len(void) {
  return (size_t)(s_record_end - s_record_start);
}

static uint32_t prv_timer_value(const struct pbl_analytics_timer *t, uint64_t now) {
  uint32_t value_ms = t->value_ms;

  if (t->running) {
    value_ms += (uint32_t)(((now - t->start_ticks) * 1000U) / PBL_TICK_HZ);
  }

  return value_ms;
}

static void prv_record_metrics(uint8_t *record, uint64_t now) {
  size_t build_id_len;
  const uint8_t *build_id = pbl_build_id_get(&build_id_len);

  memset(record, 0, HEARTBEAT_HEADER_LEN);
  record[0] = HEARTBEAT_RECORD_VERSION;
  pbl_put_le64(pbl_realtime(), &record[1]);
  memcpy(&record[1 + sizeof(uint64_t)], build_id, PBL_MIN(BUILD_ID_EXPECTED_LEN, build_id_len));
  record += HEARTBEAT_HEADER_LEN;

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_metric, analytics_m, m) {
    if (m->type == PBL_ANALYTICS_TYPE_STRING) {
      strncpy((char *)record, m->state, m->len);
      record[m->len] = '\0';
    } else if (m->type == PBL_ANALYTICS_TYPE_TIMER) {
      pbl_put_le32(prv_timer_value(m->state, now), record);
    } else {
      pbl_put_le32((uint32_t)*(const int32_t *)m->state, record);
      if (m->type >= PBL_ANALYTICS_TYPE_SCALED_UNSIGNED) {
        pbl_put_le16(m->scale, &record[sizeof(uint32_t)]);
      }
    }

    record += prv_metric_len(m);
  }
}

// Running timers keep running, from now on
static void prv_reset_metrics(uint64_t now) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_metric, analytics_m, m) {
    if (m->type == PBL_ANALYTICS_TYPE_STRING) {
      ((char *)m->state)[0] = '\0';
    } else if (m->type == PBL_ANALYTICS_TYPE_TIMER) {
      struct pbl_analytics_timer *t = m->state;

      t->value_ms = 0U;
      t->start_ticks = now;
    } else {
      *(int32_t *)m->state = 0;
    }
  }
}

// Apps pass `key` straight through, so it must be one of the metrics before it is dereferenced
static bool prv_is_metric(const struct pbl_analytics_metric *m) {
  uintptr_t start = (uintptr_t)PBL_ITERABLE_SECTION_START(analytics_m);
  uintptr_t end = (uintptr_t)PBL_ITERABLE_SECTION_END(analytics_m);
  uintptr_t addr = (uintptr_t)m;

  return (addr >= start) && (addr < end) && (((addr - start) % sizeof(*m)) == 0U);
}

static int32_t *prv_integer(const struct pbl_analytics_metric *m) {
  if (!prv_is_metric(m) || (m->type >= PBL_ANALYTICS_TYPE_TIMER)) {
    return nullptr;
  }

  return m->state;
}

static struct pbl_analytics_timer *prv_timer(const struct pbl_analytics_metric *m) {
  if (!prv_is_metric(m) || (m->type != PBL_ANALYTICS_TYPE_TIMER)) {
    return nullptr;
  }

  return m->state;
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
  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  uint64_t now = pbl_uptime_ticks();
  prv_record_metrics(s_record_start, now);
  prv_reset_metrics(now);
  pbl_mutex_unlock(&s_mutex);

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_storage, analytics_st, st) {
    int ret = st->store(s_record_start, prv_record_len());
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
  size_t len = prv_record_len();

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_storage, analytics_st, st) {
    if (st->init != nullptr) {
      int ret = st->init(len);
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

PBL_SYSCALL(void, sys_pbl_analytics_set_signed, (VAL, const struct pbl_analytics_metric *, key),
            (VAL, int32_t, signed_value)) {
  int32_t *value = prv_integer(key);
  if (value == nullptr) {
    return;
  }

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  *value = signed_value;
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_set_unsigned, (VAL, const struct pbl_analytics_metric *, key),
            (VAL, uint32_t, unsigned_value)) {
  int32_t *value = prv_integer(key);
  if (value == nullptr) {
    return;
  }

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  *value = (int32_t)unsigned_value;
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_set_string, (VAL, const struct pbl_analytics_metric *, key),
            (STRN, const char *, value, ANALYTICS_STRING_MAX_LEN)) {
  if (!prv_is_metric(key) || (key->type != PBL_ANALYTICS_TYPE_STRING)) {
    return;
  }

  char *str = key->state;

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  strncpy(str, value, key->len);
  str[key->len] = '\0';
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_timer_start, (VAL, const struct pbl_analytics_metric *, key)) {
  struct pbl_analytics_timer *t = prv_timer(key);
  if (t == nullptr) {
    return;
  }

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (!t->running) {
    t->running = true;
    t->start_ticks = pbl_uptime_ticks();
  }
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_timer_stop, (VAL, const struct pbl_analytics_metric *, key)) {
  struct pbl_analytics_timer *t = prv_timer(key);
  if (t == nullptr) {
    return;
  }

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  if (t->running) {
    uint64_t elapsed = pbl_uptime_ticks() - t->start_ticks;
    t->value_ms += (uint32_t)((elapsed * 1000U) / PBL_TICK_HZ);
    t->running = false;
  }
  pbl_mutex_unlock(&s_mutex);
}

PBL_SYSCALL(void, sys_pbl_analytics_add, (VAL, const struct pbl_analytics_metric *, key),
            (VAL, int32_t, amount)) {
  int32_t *value = prv_integer(key);
  if (value == nullptr) {
    return;
  }

  pbl_mutex_lock(&s_mutex, PBL_FOREVER);
  *value += amount;
  pbl_mutex_unlock(&s_mutex);
}

#ifdef CONFIG_SHELL
#include <pbl/shell/shell.h>

static int prv_cmd_heartbeat(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_sys_work_call(prv_heartbeat_sys_work_cb, nullptr);
  return 0;
}

static void prv_print_metric(const struct pbl_shell *sh, const struct pbl_analytics_metric *m,
                             uint64_t now) {
  int32_t v;

  switch (m->type) {
    case PBL_ANALYTICS_TYPE_STRING:
      pbl_shell_print(sh, "%s=%s", m->name, (const char *)m->state);
      return;
    case PBL_ANALYTICS_TYPE_TIMER:
      pbl_shell_print(sh, "%s=%" PRIu32 " ms", m->name, prv_timer_value(m->state, now));
      return;
    default:
      break;
  }

  v = *(const int32_t *)m->state;
  switch (m->type) {
    case PBL_ANALYTICS_TYPE_UNSIGNED:
      pbl_shell_print(sh, "%s=%" PRIu32, m->name, (uint32_t)v);
      break;
    case PBL_ANALYTICS_TYPE_SIGNED:
      pbl_shell_print(sh, "%s=%" PRId32, m->name, v);
      break;
    case PBL_ANALYTICS_TYPE_SCALED_UNSIGNED:
      pbl_shell_print(sh, "%s=%" PRIu32 ".%" PRIu32, m->name, (uint32_t)v / m->scale,
                      (uint32_t)v % m->scale);
      break;
    default:
      pbl_shell_print(sh, "%s=%" PRId32 ".%" PRIu32, m->name, v / m->scale,
                      (uint32_t)PBL_ABS(v % m->scale));
      break;
  }
}

static int prv_cmd_metrics(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint64_t now = pbl_uptime_ticks();

  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_analytics_metric, analytics_m, m) {
    prv_print_metric(sh, m, now);
  }

  return 0;
}

PBL_SHELL_SUBCMD_SET_CREATE(sub_analytics);
PBL_SHELL_CMD_REGISTER(analytics, sub_analytics, "Analytics", nullptr);
PBL_SHELL_SUBCMD_ADD(sub_analytics, heartbeat, nullptr, "Collect a heartbeat now",
                     prv_cmd_heartbeat, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_analytics, metrics, nullptr, "Dump the current metrics", prv_cmd_metrics,
                     0, 0);
#endif
