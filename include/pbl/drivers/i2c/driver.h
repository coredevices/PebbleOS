/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/i2c.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/timer.h>

/**
 * @defgroup drivers_i2c_driver I2C controller drivers
 * @ingroup drivers_i2c
 * @brief Interface for I2C controller drivers.
 *
 * A driver embeds a struct pbl_i2c_bus in its instance, sets it up with
 * PBL_I2C_BUS_STATE_DEFINE() and PBL_I2C_BUS_INIT(), and implements the
 * struct pbl_i2c_bus_ops the class calls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_i2c_bus_state {
  struct pbl_mutex lock;
  uint32_t users;
  const struct pbl_i2c_bus *bus;
  struct pbl_timer timer;
  struct pbl_i2c_async *head;
  struct pbl_i2c_async *tail;
  bool busy;
  bool powered;
};
/** @endcond */

/**
 * @brief Bus driver operations.
 *
 * Called with interrupts locked, possibly from an ISR, so they must not block, but for init, get
 * and put. The class layer owns queueing, power and timeouts; the driver moves a transfer over the
 * wire and reports its outcome with pbl_i2c_bus_complete().
 */
struct pbl_i2c_bus_ops {
  /** Configure the controller, leaving it disabled. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_i2c_bus *bus);
  /**
   * Optional. Turn on what the bus needs besides its controller, such as the supply of its
   * pull-ups, for its first user. Called from a thread, and may block. Returns 0 or a negative
   * errno.
   */
  int (*get)(const struct pbl_i2c_bus *bus);
  /** With @c get. Turn it off, after the last user. */
  void (*put)(const struct pbl_i2c_bus *bus);
  /** Power the controller up. */
  void (*enable)(const struct pbl_i2c_bus *bus);
  /** Power the controller down. */
  void (*disable)(const struct pbl_i2c_bus *bus);
  /**
   * Start a transfer of @p num_msgs validated messages to @p addr. Returns 0 if
   * pbl_i2c_bus_complete() will be called, or a negative errno, e.g. @c -ENOTSUP for a sequence
   * the controller cannot issue.
   */
  int (*start)(const struct pbl_i2c_bus *bus, uint16_t addr, struct pbl_i2c_msg *msgs,
               uint8_t num_msgs);
  /** Stop the transfer in flight, which then never completes, and reset the controller. */
  void (*abort)(const struct pbl_i2c_bus *bus);
};

/**
 * @brief Define the class state of bus @p sym, for the @c PBL_I2C_*_DEFINE() macro of a driver.
 *
 * @param sym Symbol of the bus instance.
 */
#define PBL_I2C_BUS_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);       \
  static struct pbl_i2c_bus_state sym##_i2c_state

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_i2c_bus_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_i2c_bus of bus @p sym.
 *
 * @param sym Symbol of the bus instance, with its state defined by PBL_I2C_BUS_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_I2C_BUS_INIT(sym, _name, _parent, _ops)                                              \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_i2c_bus_dev_init, _parent, &pbl_i2c_bus_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_i2c_state,                                                                   \
  }

/**
 * @brief Device init of every bus: sets the class state up, then calls the driver's init.
 *
 * @param dev Bus device.
 * @return 0 or a negative errno.
 */
int pbl_i2c_bus_dev_init(const struct pbl_device *dev);

/**
 * @brief Report the outcome of the transfer in flight.
 *
 * Called by the bus driver from its interrupt handler, which may then start the next queued
 * transfer.
 *
 * @param bus Bus.
 * @param status 0 or a negative errno, see @ref drivers_i2c.
 */
void pbl_i2c_bus_complete(const struct pbl_i2c_bus *bus, int status);

/** @} */
