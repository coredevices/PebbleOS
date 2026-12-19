/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_pm_runtime Runtime power management
 * @ingroup drivers_pm
 * @brief Power devices down while nobody uses them.
 *
 * Each device counts its users. Code about to use a device takes a reference with
 * pbl_pm_runtime_resume_and_get(), which powers it up if needed, and drops it with
 * pbl_pm_runtime_put() when done. Once a device has no user and no active child, the system work
 * queue powers it down, after its autosuspend delay if it uses one. Powering a device up first
 * powers up its parent, which stays up while any child is active.
 *
 * Devices are powered down and up by the @c runtime_suspend and @c runtime_resume callbacks of
 * their class, see struct pbl_dev_pm_ops.
 *
 * Runtime power management starts disabled. The init of a device powers it up, then tells it is
 * active and enables it:
 *
 * @code{.c}
 * static int prv_init(const struct pbl_device *dev) {
 *   prv_power_up(dev);
 *   pbl_pm_runtime_set_active(dev);
 *   pbl_pm_runtime_enable(dev);
 *   return 0;
 * }
 * @endcode
 *
 * Callbacks run from a thread, and may block, so references are taken from threads. They are
 * dropped from any context. A device marked with pbl_pm_runtime_irq_safe() has callbacks that
 * never block: they run with interrupts locked, and references to it are also taken from ISRs.
 *
 * Without @c CONFIG_PM these functions do nothing: devices stay up from their init on, and
 * pbl_pm_runtime_resume_and_get() returns 0.
 * @{
 */

#ifdef CONFIG_PM

/**
 * @brief Take a reference on a device, powering it up if needed.
 *
 * From a thread, or from any context for a device marked with pbl_pm_runtime_irq_safe().
 *
 * @param dev Device.
 * @return 0 with a reference taken, or a negative errno without: @c -EACCES if runtime power
 *         management is disabled and the device is not active, or what its callback returned.
 */
int pbl_pm_runtime_resume_and_get(const struct pbl_device *dev);

/**
 * @brief Take a reference on a device without powering it up.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_get_noresume(const struct pbl_device *dev);

/**
 * @brief Drop a reference; the last one queues powering the device down.
 *
 * From any context.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_put(const struct pbl_device *dev);

/**
 * @brief Drop a reference; the last one powers the device down before returning.
 *
 * From a thread, or from any context for a device marked with pbl_pm_runtime_irq_safe(). A device
 * using autosuspend is still powered down after its delay.
 *
 * @param dev Device.
 * @return 0, or what its callback returned.
 */
int pbl_pm_runtime_put_sync(const struct pbl_device *dev);

/**
 * @brief Drop a reference without powering the device down.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_put_noidle(const struct pbl_device *dev);

/**
 * @brief Mark a device busy now and drop a reference, see pbl_pm_runtime_use_autosuspend().
 *
 * From any context.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_put_autosuspend(const struct pbl_device *dev);

/**
 * @brief Note that a device was just used, which delays powering it down.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_mark_last_busy(const struct pbl_device *dev);

/**
 * @brief Power a device down only once it has been idle for its autosuspend delay.
 *
 * For a device that is expensive to power up again, or used in bursts.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_use_autosuspend(const struct pbl_device *dev);

/**
 * @brief Set the autosuspend delay of a device.
 *
 * @param dev Device.
 * @param ms Time it has to stay idle before it is powered down, in milliseconds.
 */
void pbl_pm_runtime_set_autosuspend_delay(const struct pbl_device *dev, uint16_t ms);

/**
 * @brief Tell that a device is powered up, before enabling runtime power management.
 *
 * Keeps its parent up while it is active.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_set_active(const struct pbl_device *dev);

/**
 * @brief Enable runtime power management of a device.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_enable(const struct pbl_device *dev);

/**
 * @brief Disable runtime power management of a device, leaving it in its current state.
 *
 * Waits for a callback in progress. From a thread.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_disable(const struct pbl_device *dev);

/**
 * @brief Mark the callbacks of a device as never blocking.
 *
 * They then run with interrupts locked, and references to the device may be taken from ISRs. A
 * parent whose callbacks may block is kept up from now on. Before enabling runtime power
 * management, from a thread.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_irq_safe(const struct pbl_device *dev);

/**
 * @brief Keep a device up whether it is used or not, e.g. while measuring.
 *
 * From a thread.
 *
 * @param dev Device.
 */
void pbl_pm_runtime_forbid(const struct pbl_device *dev);

/**
 * @brief Let a device be powered down again, after pbl_pm_runtime_forbid().
 *
 * @param dev Device.
 */
void pbl_pm_runtime_allow(const struct pbl_device *dev);

/**
 * @brief Queue powering a device down, if it is idle.
 *
 * Called by the device model once a device is initialized. From any context.
 *
 * @param dev Device.
 */
void pbl_pm_request_idle(const struct pbl_device *dev);

/**
 * @brief Get the runtime power state of a device.
 *
 * @param dev Device.
 * @return One of @ref pbl_rpm_status.
 */
enum pbl_rpm_status pbl_pm_runtime_status(const struct pbl_device *dev);

#else

static inline int pbl_pm_runtime_resume_and_get(const struct pbl_device *dev) {
  (void)dev;
  return 0;
}

static inline void pbl_pm_runtime_get_noresume(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_put(const struct pbl_device *dev) {
  (void)dev;
}

static inline int pbl_pm_runtime_put_sync(const struct pbl_device *dev) {
  (void)dev;
  return 0;
}

static inline void pbl_pm_runtime_put_noidle(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_put_autosuspend(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_mark_last_busy(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_use_autosuspend(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_set_autosuspend_delay(const struct pbl_device *dev, uint16_t ms) {
  (void)dev;
  (void)ms;
}

static inline void pbl_pm_runtime_set_active(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_enable(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_disable(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_irq_safe(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_forbid(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_runtime_allow(const struct pbl_device *dev) {
  (void)dev;
}

static inline void pbl_pm_request_idle(const struct pbl_device *dev) {
  (void)dev;
}

static inline enum pbl_rpm_status pbl_pm_runtime_status(const struct pbl_device *dev) {
  (void)dev;
  return PBL_RPM_ACTIVE;
}

#endif

/** @} */
