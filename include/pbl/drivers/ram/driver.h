/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/ram.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_ram_driver RAM drivers
 * @ingroup drivers_ram
 * @brief Interface for RAM drivers.
 *
 * A driver embeds a struct pbl_ram in its instance, sets it up with PBL_RAM_STATE_DEFINE() and
 * PBL_RAM_INIT(), and implements the struct pbl_ram_ops the class calls.
 * @{
 */

/** @brief Driver operations, called with the device lock held unless noted. */
struct pbl_ram_ops {
  /**
   * Bring the memory up, powered off, and set where it is mapped and its size in the state.
   * Returns 0 or a negative errno.
   */
  int (*init)(const struct pbl_ram *ram);
  /** Optional. Power the memory on. Returns 0 or a negative errno. */
  int (*power_on)(const struct pbl_ram *ram);
  /**
   * Optional, with @c power_on. Power the memory off, losing its contents. Runs with interrupts
   * disabled. Returns 0 or a negative errno.
   */
  int (*power_off)(const struct pbl_ram *ram);
  /**
   * Optional. Put the memory in a state that keeps its contents with less power. Runs in deep
   * sleep entry, with interrupts disabled. Returns 0 or a negative errno.
   */
  int (*retain)(const struct pbl_ram *ram);
  /**
   * With @c retain. Leave that state. Runs in deep sleep exit, with interrupts disabled. Returns
   * 0 or a negative errno.
   */
  int (*resume)(const struct pbl_ram *ram);
  /**
   * Optional. Wait until the memory has taken everything written to it. Runs before the CPU
   * stops its clocks, with interrupts disabled. Returns 0 or a negative errno.
   */
  int (*quiesce)(const struct pbl_ram *ram);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_ram_state {
  struct pbl_mutex lock;
  uintptr_t base;
  size_t size;
  uint32_t users;
  uint32_t power_cycles;
  volatile bool on;
  volatile bool busy;
  volatile bool retained;
};
/** @endcond */

/** @brief RAM device. */
struct pbl_ram {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_ram_ops *ops;
  /** Runtime state. */
  struct pbl_ram_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_ram_class;
int pbl_ram_dev_init(const struct pbl_device *dev);
/** @endcond */

#define PBL_RAM_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_ram_state sym##_ram_state = {.lock = PBL_MUTEX_INITIALIZER}

#define PBL_RAM_INIT(sym, _name, _parent, _ops)                                          \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_ram_dev_init, _parent, &pbl_ram_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_ram_state,                                                           \
  }

/** @} */
