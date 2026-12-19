/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/esc.h>
#include <pbl/kernel/mutex.h>

/**
 * @defgroup drivers_esc_driver EtherCAT slave controller drivers
 * @ingroup drivers_esc
 * @brief Interface for EtherCAT slave controller drivers.
 *
 * A driver embeds a struct pbl_esc in its instance, sets it up with PBL_ESC_STATE_DEFINE() and
 * PBL_ESC_INIT(), and implements the struct pbl_esc_ops the class calls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_esc_state {
  struct pbl_mutex lock;
  pbl_esc_callback_t cb;
  void *arg;
};
/** @endcond */

/**
 * @brief Controller driver operations.
 *
 * init() is called from the device init, the others from a thread with the device lock held.
 */
struct pbl_esc_ops {
  /** Bring the controller up, its interrupts disabled. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_esc *esc);
  /** Read ESC memory, within its size. Returns 0 or a negative errno. */
  int (*read)(const struct pbl_esc *esc, uint16_t addr, void *buf, size_t len);
  /** Write ESC memory, within its size. Returns 0 or a negative errno. */
  int (*write)(const struct pbl_esc *esc, uint16_t addr, const void *buf, size_t len);
  /** Enable or disable the interrupts. Returns 0 or a negative errno. */
  int (*set_events)(const struct pbl_esc *esc, bool enable);
  /** Optional. Load the SII EEPROM content. Returns 0 or a negative errno. */
  int (*set_sii)(const struct pbl_esc *esc, const void *sii, size_t len);
};

/** @brief An EtherCAT slave controller. */
struct pbl_esc {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_esc_ops *ops;
  /** Runtime state. */
  struct pbl_esc_state *state;
  /** Size of the ESC memory in bytes, registers and process data RAM. */
  uint32_t mem_size;
};

/**
 * @brief Define the class state of controller @p sym, for the @c PBL_ESC_*_DEFINE() macro of a
 * driver.
 *
 * @param sym Symbol of the controller instance.
 */
#define PBL_ESC_STATE_DEFINE(sym)                 \
  PBL_DEVICE_STATE_DEFINE(sym);                   \
  static struct pbl_esc_state sym##_esc_state = { \
    .lock = PBL_MUTEX_INITIALIZER,                \
  }

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_esc_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_esc of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_ESC_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _mem_size Size of the ESC memory in bytes.
 */
#define PBL_ESC_INIT(sym, _name, _parent, _ops, _mem_size)                               \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_esc_dev_init, _parent, &pbl_esc_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_esc_state,                                                           \
    .mem_size = (_mem_size),                                                             \
  }

/**
 * @brief Device init of every controller: calls the driver's init.
 *
 * @param dev Controller device.
 * @return 0 or a negative errno.
 */
int pbl_esc_dev_init(const struct pbl_device *dev);

/**
 * @brief Hand events to the event callback.
 *
 * Called by the controller driver from its interrupt.
 *
 * @param esc Controller.
 * @param events Events, @c PBL_ESC_EVENT_* flags.
 */
void pbl_esc_report_events(const struct pbl_esc *esc, uint32_t events);

/** @} */
