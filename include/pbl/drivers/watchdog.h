/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/device.h>
#include <pbl/drivers/mcu_reboot_reason.h>

/**
 * @defgroup drivers_watchdog Watchdog
 * @ingroup drivers
 * @brief Hardware watchdog and reset cause.
 *
 * A watchdog device starts counting when it comes up, and resets the system unless it is fed
 * in time.
 *
 * @code{.c}
 * // periodically
 * (void)pbl_watchdog_feed(WATCHDOG);
 * @endcode
 * @{
 */

struct pbl_watchdog;

/**
 * @brief Watchdog expiry callback.
 *
 * Called from the watchdog interrupt, just before the reset, preempting the thread that was
 * running: there is only time to note where it was.
 *
 * @param arg Argument given to pbl_watchdog_set_callback().
 */
typedef void (*pbl_watchdog_callback_t)(void *arg);

/** @brief Watchdog driver operations. */
struct pbl_watchdog_ops {
  /** Optional. Configure and start the watchdog. */
  int (*init)(const struct pbl_watchdog *wdt);
  /** Restart the countdown. */
  int (*feed)(const struct pbl_watchdog *wdt);
  /** Optional, with stop. Start the watchdog again after a stop. */
  int (*start)(const struct pbl_watchdog *wdt);
  /** Optional. Stop the watchdog. */
  int (*stop)(const struct pbl_watchdog *wdt);
  /** Optional. Subscribe to the watchdog expiring. */
  int (*set_callback)(const struct pbl_watchdog *wdt, pbl_watchdog_callback_t cb, void *arg);
  /** Optional. Read and clear the cause of the last reset. */
  int (*reset_cause)(const struct pbl_watchdog *wdt, struct pbl_mcu_reboot_reason *cause);
};

/** @brief Watchdog device. */
struct pbl_watchdog {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_watchdog_ops *ops;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_watchdog_class;
int pbl_watchdog_dev_init(const struct pbl_device *dev);
/** @endcond */

/** @brief Hardware watchdog of the board. */
extern const struct pbl_watchdog *const WATCHDOG;

/**
 * @brief Define the state of a watchdog device.
 *
 * @param sym Symbol of the device.
 */
#define PBL_WATCHDOG_STATE_DEFINE(sym) PBL_DEVICE_STATE_DEFINE(sym)

/**
 * @brief Initializer of a watchdog device.
 *
 * @param sym Symbol of the device.
 * @param _name Name.
 * @param _parent Parent device, or nullptr.
 * @param _ops Driver operations.
 */
#define PBL_WATCHDOG_INIT(sym, _name, _parent, _ops)                                               \
  {                                                                                                \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_watchdog_dev_init, _parent, &pbl_watchdog_class), \
    .ops = (_ops),                                                                                 \
  }

/**
 * @brief Restart the watchdog countdown.
 *
 * @param wdt Watchdog.
 * @retval 0 Fed.
 * @retval -ENODEV The watchdog is not ready.
 */
int pbl_watchdog_feed(const struct pbl_watchdog *wdt);

/**
 * @brief Start the watchdog again after pbl_watchdog_stop().
 *
 * @param wdt Watchdog.
 * @retval 0 Started.
 * @retval -ENODEV The watchdog is not ready.
 * @retval -ENOTSUP The watchdog cannot be stopped.
 */
int pbl_watchdog_start(const struct pbl_watchdog *wdt);

/**
 * @brief Stop the watchdog.
 *
 * @param wdt Watchdog.
 * @retval 0 Stopped.
 * @retval -ENODEV The watchdog is not ready.
 * @retval -ENOTSUP Nothing stops the watchdog once started but a reset.
 */
int pbl_watchdog_stop(const struct pbl_watchdog *wdt);

/**
 * @brief Subscribe to the watchdog expiring.
 *
 * Only for a watchdog raising an interrupt before it resets. The callback does not run while
 * interrupts are locked.
 *
 * @param wdt Watchdog.
 * @param cb Callback, or nullptr to unsubscribe.
 * @param arg Argument passed to @p cb.
 * @retval 0 Subscribed.
 * @retval -ENODEV The watchdog is not ready.
 * @retval -ENOTSUP The watchdog does not interrupt before it resets.
 */
int pbl_watchdog_set_callback(const struct pbl_watchdog *wdt, pbl_watchdog_callback_t cb,
                              void *arg);

/**
 * @brief Read and clear the cause of the last reset.
 *
 * @param wdt Watchdog.
 * @param[out] cause Reset cause, causes the hardware cannot report left clear.
 * @retval 0 Read.
 * @retval -ENODEV The watchdog is not ready.
 * @retval -ENOTSUP The hardware does not report the reset cause.
 */
int pbl_watchdog_reset_cause(const struct pbl_watchdog *wdt, struct pbl_mcu_reboot_reason *cause);

#ifdef CONFIG_WATCHDOG

/** @brief Configure the watchdog, without starting it. */
void watchdog_init(void);
/** @brief Start the watchdog. */
void watchdog_start(void);
/** @brief Stop the watchdog. */
void watchdog_stop(void);

/** @brief Restart the watchdog countdown. */
void watchdog_feed(void);

/**
 * @brief Check whether the last reset was caused by the watchdog.
 *
 * @return true after a watchdog reset.
 */
bool watchdog_check_reset_flag(void);
/**
 * @brief Read and clear the hardware reset cause.
 *
 * @return Reset cause, also cached for watchdog_get_reset_flag().
 */
struct pbl_mcu_reboot_reason watchdog_clear_reset_flag(void);

/**
 * @brief Get the reset cause read by the last watchdog_clear_reset_flag().
 *
 * @return Cached reset cause.
 */
struct pbl_mcu_reboot_reason watchdog_get_reset_flag(void);

#ifdef CONFIG_WATCHDOG_CALLBACK
/**
 * @brief Subscribe to the watchdog expiring.
 *
 * Only for a watchdog raising an interrupt before it resets. The callback does not run while
 * interrupts are locked.
 *
 * @param cb Callback, or NULL to unsubscribe.
 * @param arg Argument passed to @p cb.
 * @retval 0 Subscribed.
 */
int watchdog_set_callback(pbl_watchdog_callback_t cb, void *arg);
#endif

#else

/** @cond INTERNAL_HIDDEN */
static inline void watchdog_init(void) {
}
static inline void watchdog_start(void) {
}
static inline void watchdog_stop(void) {
}
static inline void watchdog_feed(void) {
}
static inline bool watchdog_check_reset_flag(void) {
  return false;
}
static inline struct pbl_mcu_reboot_reason watchdog_clear_reset_flag(void) {
  return (struct pbl_mcu_reboot_reason){};
}
static inline struct pbl_mcu_reboot_reason watchdog_get_reset_flag(void) {
  return (struct pbl_mcu_reboot_reason){};
}
/** @endcond */

#endif

/** @} */
