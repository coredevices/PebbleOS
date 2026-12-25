/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/device.h>
#include <pbl/drivers/rtc.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_rtc_driver RTC drivers
 * @ingroup drivers_rtc
 * @brief Interface for RTC drivers.
 *
 * A driver embeds a struct pbl_rtc in its instance, sets it up with PBL_RTC_STATE_DEFINE() and
 * PBL_RTC_INIT(), and implements the struct pbl_rtc_ops the class calls.
 * @{
 */

/** @brief RTC driver operations, called with the device lock held, but for get_range. */
struct pbl_rtc_ops {
  /** Read the time, UTC seconds since the epoch. */
  int (*get_time)(const struct pbl_rtc *rtc, time_t *t);
  /** Set the time, UTC seconds since the epoch. */
  int (*set_time)(const struct pbl_rtc *rtc, time_t t);
  /** Get the range of times the RTC holds, the only ones passed to set_time. */
  void (*get_range)(const struct pbl_rtc *rtc, time_t *min, time_t *max);
  /** Optional. Arm the alarm, replacing an armed one. */
  int (*set_alarm)(const struct pbl_rtc *rtc, time_t t, pbl_rtc_alarm_callback_t cb,
                   void *user_data);
  /** Optional. Disarm the alarm. */
  int (*cancel_alarm)(const struct pbl_rtc *rtc);
};

/** @brief RTC class state. */
struct pbl_rtc_state {
  /** Device lock. */
  struct pbl_mutex lock;
};

/** @brief RTC. */
struct pbl_rtc {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_rtc_ops *ops;
  /** Class state. */
  struct pbl_rtc_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_rtc_class;
/** @endcond */

/**
 * @brief Define the state of an RTC, its device's and its class's.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_RTC_STATE_DEFINE(sym)                       \
  PBL_DEVICE_STATE_DEFINE(sym);                         \
  static struct pbl_rtc_state sym##_rtc_class_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                      \
  }

/**
 * @brief Initialize a struct pbl_rtc.
 *
 * @param sym Symbol of the instance, with its state defined by PBL_RTC_STATE_DEFINE().
 * @param _name Device name.
 * @param _init Init function, or NULL.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_RTC_INIT(sym, _name, _init, _parent, _ops)                        \
  {                                                                           \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, _parent, &pbl_rtc_class), \
    .ops = (_ops),                                                            \
    .state = &sym##_rtc_class_state,                                          \
  }

/** @} */
