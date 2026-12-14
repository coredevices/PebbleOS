/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

struct pbl_device;

/**
 * @defgroup drivers_pm Device power management
 * @ingroup drivers_device
 * @brief Power management callbacks and state of a device.
 *
 * See @ref drivers_pm_runtime for runtime power management.
 * @{
 */

/**
 * @brief Power management callbacks of a device class.
 *
 * A callback left NULL succeeds without doing anything.
 */
struct pbl_dev_pm_ops {
  /**
   * Power the device down: it is idle and no child is active. Returns 0, or a negative errno to
   * leave it active.
   */
  int (*runtime_suspend)(const struct pbl_device *dev);
  /** Power the device up. Returns 0 or a negative errno. */
  int (*runtime_resume)(const struct pbl_device *dev);
};

/**
 * @brief Point at power management callbacks only with @c CONFIG_PM.
 *
 * Without it the callbacks are referenced, so they build and are not flagged as unused, but are
 * left out of the image.
 *
 * @param _ops Pointer to a struct pbl_dev_pm_ops.
 */
#ifdef CONFIG_PM
#define PBL_PM_PTR(_ops) (_ops)
#else
#define PBL_PM_PTR(_ops) ((true) ? nullptr : (_ops))
#endif

/** @brief Runtime power state of a device. */
enum pbl_rpm_status {
  /** Powered down, or not managed. */
  PBL_RPM_SUSPENDED,
  /** Powered up. */
  PBL_RPM_ACTIVE,
  /** Being powered up. */
  PBL_RPM_RESUMING,
  /** Being powered down. */
  PBL_RPM_SUSPENDING,
};

/** @brief Runtime power management state of a device, part of its struct pbl_device_state. */
struct pbl_dev_pm_info {
  /** @cond INTERNAL_HIDDEN */
  uint32_t last_busy;
  uint16_t autosuspend_delay_ms;
  uint8_t usage_count;
  uint8_t child_count;
  uint8_t runtime_status : 2;
  uint8_t enabled : 1;
  uint8_t forbidden : 1;
  uint8_t irq_safe : 1;
  uint8_t use_autosuspend : 1;
  uint8_t request_idle : 1;
  /** @endcond */
};

/** @} */
