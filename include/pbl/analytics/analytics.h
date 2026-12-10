/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/compiler.h>
#include <pbl/kernel/section.h>

/**
 * @defgroup analytics Analytics
 * @ingroup subsys
 * @brief Metrics collected into periodic heartbeats.
 *
 * Metrics are defined next to the code that updates them, as unsigned, signed, scaled, timer or
 * string metrics, and gathered at link time. Values accumulate over a heartbeat period (one hour)
 * and are then handed to the analytics storages, and reset for the next period. Running timers
 * keep running across heartbeats. Without @c CONFIG_ANALYTICS the macros only evaluate their
 * value.
 *
 * The update functions are syscalls, so they may be used from apps as well as from the kernel.
 * Metrics are updated by name; a metric used in a file other than the one defining it is declared
 * by the macros themselves.
 *
 * Metrics that are only worth computing once per period are refreshed by a collector, which runs
 * right before each heartbeat on the system task.
 *
 * @code{.c}
 * PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(button_pressed_count);
 * PBL_ANALYTICS_METRIC_DEFINE_TIMER(backlight_on_time_ms);
 * PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(pfs_space_free_kb);
 *
 * PBL_ANALYTICS_ADD(button_pressed_count, 1);
 *
 * PBL_ANALYTICS_TIMER_START(backlight_on_time_ms);
 * ...
 * PBL_ANALYTICS_TIMER_STOP(backlight_on_time_ms);
 *
 * static void prv_collect_pfs_stats(void) {
 *   PBL_ANALYTICS_SET_UNSIGNED(pfs_space_free_kb, get_available_pfs_space() / 1024);
 * }
 * PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_pfs_stats);
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
enum pbl_analytics_type {
  PBL_ANALYTICS_TYPE_UNSIGNED,
  PBL_ANALYTICS_TYPE_SIGNED,
  PBL_ANALYTICS_TYPE_SCALED_UNSIGNED,
  PBL_ANALYTICS_TYPE_SCALED_SIGNED,
  PBL_ANALYTICS_TYPE_TIMER,
  PBL_ANALYTICS_TYPE_STRING,
};

struct pbl_analytics_timer {
  uint32_t value_ms;
  bool running;
  uint64_t start_ticks;
};
/** @endcond */

/** @brief Metric, defined with one of the @c PBL_ANALYTICS_METRIC_DEFINE_ macros. */
struct pbl_analytics_metric {
  /** @cond INTERNAL_HIDDEN */
  void *state;
  uint8_t type;
  uint8_t len;
  uint16_t scale;
#ifdef CONFIG_SHELL
  const char *name;
#endif
  /** @endcond */
};

/** @brief A function that refreshes metrics right before each heartbeat. */
struct pbl_analytics_collector {
  /** Function called on the system task. */
  void (*collect)(void);
};

/**
 * @brief Metric by name.
 *
 * @param key_name Metric name.
 */
#define PBL_ANALYTICS_KEY(key_name) (&pbl_analytics_metric__##key_name)

/**
 * @brief Declare a metric defined in another file.
 *
 * Only needed for @ref PBL_ANALYTICS_KEY; the update macros declare the metric themselves.
 *
 * @param key_name Metric name.
 */
#define PBL_ANALYTICS_METRIC_DECLARE(key_name) \
  extern const struct pbl_analytics_metric pbl_analytics_metric__##key_name

/**
 * @brief Initialize the storages and start the hourly heartbeat timer.
 *
 * Metrics can be updated before, so it can run once the storages' dependencies are up.
 */
void pbl_analytics_init(void);

/**
 * @brief Set a signed metric.
 *
 * @param key Metric.
 * @param signed_value New value.
 */
void sys_pbl_analytics_set_signed(const struct pbl_analytics_metric *key, int32_t signed_value);

/**
 * @brief Set an unsigned metric.
 *
 * @param key Metric.
 * @param unsigned_value New value.
 */
void sys_pbl_analytics_set_unsigned(const struct pbl_analytics_metric *key,
                                    uint32_t unsigned_value);

/**
 * @brief Set a string metric.
 *
 * The string is copied and truncated to the length defined for the metric. Strings passed from
 * an app must lie in the app's memory region.
 *
 * @param key Metric.
 * @param value NUL-terminated string.
 */
void sys_pbl_analytics_set_string(const struct pbl_analytics_metric *key, const char *value);

/**
 * @brief Start a timer metric.
 *
 * Has no effect if the timer is already running.
 *
 * @param key Metric.
 */
void sys_pbl_analytics_timer_start(const struct pbl_analytics_metric *key);

/**
 * @brief Stop a timer metric, adding the elapsed time in milliseconds to it.
 *
 * Has no effect if the timer is not running.
 *
 * @param key Metric.
 */
void sys_pbl_analytics_timer_stop(const struct pbl_analytics_metric *key);

/**
 * @brief Add to an integer metric.
 *
 * @param key Metric.
 * @param amount Amount to add, may be negative.
 */
void sys_pbl_analytics_add(const struct pbl_analytics_metric *key, int32_t amount);

/** @cond INTERNAL_HIDDEN */
#ifdef CONFIG_SHELL
#define PRV_ANALYTICS_NAME(key_name) .name = #key_name,
#else
#define PRV_ANALYTICS_NAME(key_name)
#endif

#if UNITTEST || defined(PBL_NO_LINKER_SCRIPT)
#define PRV_ANALYTICS_SCHEMA(key_name, desc)
#else
#define PRV_ANALYTICS_SCHEMA(key_name, desc)                                   \
  static const char pbl_analytics_schema__##key_name[] PBL_USED PBL_ALIGNED(1) \
      PBL_SECTION_IMPL(".analytics_schema." #key_name) = #key_name "\0" desc;
#endif

// Each metric reserves its bytes of the heartbeat record, which the linker gathers
#if UNITTEST || defined(PBL_NO_LINKER_SCRIPT)
#ifdef __APPLE__
#define PRV_ANALYTICS_RECORD_SECTION(key_name) \
  PBL_NO_SANITIZE_ADDRESS PBL_SECTION_IMPL("__DATA,analytics_rec")
#else
#define PRV_ANALYTICS_RECORD_SECTION(key_name) \
  PBL_NO_SANITIZE_ADDRESS PBL_SECTION_IMPL("analytics_rec")
#endif
#else
#define PRV_ANALYTICS_RECORD_SECTION(key_name) PBL_SECTION_IMPL(".analytics_rec." #key_name)
#endif

#define PRV_ANALYTICS_RECORD_SPACE(key_name, size)                              \
  static uint8_t pbl_analytics_record__##key_name[size] PBL_USED PBL_ALIGNED(1) \
      PRV_ANALYTICS_RECORD_SECTION(key_name);

#define PRV_ANALYTICS_METRIC_DEFINE(key_name, _state, _type, _len, _scale, _size, desc)    \
  PRV_ANALYTICS_SCHEMA(key_name, desc)                                                     \
  PRV_ANALYTICS_RECORD_SPACE(key_name, _size)                                              \
  const struct pbl_analytics_metric pbl_analytics_metric__##key_name PBL_ITERABLE_SECTION( \
      const struct pbl_analytics_metric, analytics_m, #key_name) = {                       \
    .state = (_state),                                                                     \
    .type = (_type),                                                                       \
    .len = (_len),                                                                         \
    .scale = (_scale),                                                                     \
    PRV_ANALYTICS_NAME(key_name)                                                           \
  }

#define PRV_ANALYTICS_INTEGER_DEFINE(key_name, _type, _scale, _size, desc)                   \
  static int32_t pbl_analytics_state__##key_name;                                            \
  PRV_ANALYTICS_METRIC_DEFINE(key_name, &pbl_analytics_state__##key_name, _type, 0U, _scale, \
                              _size, desc)

#define PRV_ANALYTICS_CALL(fn, key_name, ...)                   \
  do {                                                          \
    PBL_ANALYTICS_METRIC_DECLARE(key_name);                     \
    fn(PBL_ANALYTICS_KEY(key_name) __VA_OPT__(, ) __VA_ARGS__); \
  } while (0)
/** @endcond */

#ifdef CONFIG_ANALYTICS

/**
 * @brief Define an unsigned metric.
 *
 * @param key_name Metric name, unique among metrics.
 */
#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key_name) \
  PRV_ANALYTICS_INTEGER_DEFINE(key_name, PBL_ANALYTICS_TYPE_UNSIGNED, 0U, 4U, "u")

/**
 * @brief Define a signed metric.
 *
 * @param key_name Metric name, unique among metrics.
 */
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key_name) \
  PRV_ANALYTICS_INTEGER_DEFINE(key_name, PBL_ANALYTICS_TYPE_SIGNED, 0U, 4U, "s")

/**
 * @brief Define an unsigned metric holding its value multiplied by a scale.
 *
 * @param key_name Metric name, unique among metrics.
 * @param _scale Scale, an integer literal.
 */
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key_name, _scale)                    \
  PRV_ANALYTICS_INTEGER_DEFINE(key_name, PBL_ANALYTICS_TYPE_SCALED_UNSIGNED, _scale, 6U, \
                               "U" #_scale)

/**
 * @brief Define a signed metric holding its value multiplied by a scale.
 *
 * @param key_name Metric name, unique among metrics.
 * @param _scale Scale, an integer literal.
 */
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key_name, _scale) \
  PRV_ANALYTICS_INTEGER_DEFINE(key_name, PBL_ANALYTICS_TYPE_SCALED_SIGNED, _scale, 6U, "S" #_scale)

/**
 * @brief Define a timer metric, counting milliseconds.
 *
 * @param key_name Metric name, unique among metrics.
 */
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key_name)                       \
  static struct pbl_analytics_timer pbl_analytics_state__##key_name;      \
  PRV_ANALYTICS_METRIC_DEFINE(key_name, &pbl_analytics_state__##key_name, \
                              PBL_ANALYTICS_TYPE_TIMER, 0U, 0U, 4U, "t")

/**
 * @brief Define a string metric.
 *
 * @param key_name Metric name, unique among metrics.
 * @param _len Maximum length, an integer literal of at most 255.
 */
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key_name, _len)               \
  static char pbl_analytics_state__##key_name[(_len) + 1];               \
  PRV_ANALYTICS_METRIC_DEFINE(key_name, pbl_analytics_state__##key_name, \
                              PBL_ANALYTICS_TYPE_STRING, _len, 0U, (_len) + 1, "z" #_len)

/**
 * @brief Set a signed metric by name.
 *
 * @param key_name Metric name.
 * @param signed_value New value.
 */
#define PBL_ANALYTICS_SET_SIGNED(key_name, signed_value) \
  PRV_ANALYTICS_CALL(sys_pbl_analytics_set_signed, key_name, signed_value)

/**
 * @brief Set an unsigned metric by name.
 *
 * @param key_name Metric name.
 * @param unsigned_value New value.
 */
#define PBL_ANALYTICS_SET_UNSIGNED(key_name, unsigned_value) \
  PRV_ANALYTICS_CALL(sys_pbl_analytics_set_unsigned, key_name, unsigned_value)

/**
 * @brief Set a string metric by name.
 *
 * @param key_name Metric name.
 * @param value NUL-terminated string.
 */
#define PBL_ANALYTICS_SET_STRING(key_name, value) \
  PRV_ANALYTICS_CALL(sys_pbl_analytics_set_string, key_name, value)

/**
 * @brief Start a timer metric by name.
 *
 * @param key_name Metric name.
 */
#define PBL_ANALYTICS_TIMER_START(key_name) \
  PRV_ANALYTICS_CALL(sys_pbl_analytics_timer_start, key_name)

/**
 * @brief Stop a timer metric by name.
 *
 * @param key_name Metric name.
 */
#define PBL_ANALYTICS_TIMER_STOP(key_name) \
  PRV_ANALYTICS_CALL(sys_pbl_analytics_timer_stop, key_name)

/**
 * @brief Add to an integer metric by name.
 *
 * @param key_name Metric name.
 * @param amount Amount to add, may be negative.
 */
#define PBL_ANALYTICS_ADD(key_name, amount) \
  PRV_ANALYTICS_CALL(sys_pbl_analytics_add, key_name, amount)

/**
 * @brief Define a collector.
 *
 * @param _collect Function to call, an identifier unique among collectors.
 */
#define PBL_ANALYTICS_COLLECTOR_DEFINE(_collect)                                 \
  static const struct pbl_analytics_collector pbl_analytics_collector_##_collect \
  PBL_ITERABLE_SECTION(const struct pbl_analytics_collector, analytics,          \
                       #_collect) = {.collect = (_collect)}

#else

#define PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(key_name)                static_assert(true)
#define PBL_ANALYTICS_METRIC_DEFINE_SIGNED(key_name)                  static_assert(true)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(key_name, _scale) static_assert(true)
#define PBL_ANALYTICS_METRIC_DEFINE_SCALED_SIGNED(key_name, _scale)   static_assert(true)
#define PBL_ANALYTICS_METRIC_DEFINE_TIMER(key_name)                   static_assert(true)
#define PBL_ANALYTICS_METRIC_DEFINE_STRING(key_name, _len)            static_assert(true)
#define PBL_ANALYTICS_SET_SIGNED(key_name, signed_value)              ((void)(signed_value))
#define PBL_ANALYTICS_SET_UNSIGNED(key_name, unsigned_value)          ((void)(unsigned_value))
#define PBL_ANALYTICS_SET_STRING(key_name, value)                     ((void)(value))
#define PBL_ANALYTICS_TIMER_START(key_name)                           ((void)0)
#define PBL_ANALYTICS_TIMER_STOP(key_name)                            ((void)0)
#define PBL_ANALYTICS_ADD(key_name, amount)                           ((void)(amount))
#define PBL_ANALYTICS_COLLECTOR_DEFINE(_collect)               \
  [[maybe_unused]] static const struct pbl_analytics_collector \
      pbl_analytics_collector_##_collect = {.collect = (_collect)}

#endif /* CONFIG_ANALYTICS */

/** @} */
