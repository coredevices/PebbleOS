/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/spi.h>
#include <pbl/kernel/sem.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_spi_driver SPI controller drivers
 * @ingroup drivers_spi
 * @brief Interface for SPI controller drivers.
 *
 * A driver embeds a struct pbl_spi_bus in its instance, sets it up with
 * PBL_SPI_BUS_STATE_DEFINE() and PBL_SPI_BUS_INIT(), and implements the
 * struct pbl_spi_bus_ops the class calls.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_spi_bus_state {
  struct pbl_sem lock;
  const struct pbl_spi_dev *holder;
  const struct pbl_spi_dev *dev;
  const struct pbl_spi_xfer *xfers;
  size_t num_xfers;
  size_t idx;
  pbl_spi_callback_t cb;
  void *arg;
};
/** @endcond */

/**
 * @brief Bus driver operations.
 *
 * Called with the bus lock held, but for the runtime power management ones. The class layer owns
 * locking, power, chip selects and the sequence of transfers; the driver moves one transfer over
 * the wire and reports its outcome with pbl_spi_bus_complete().
 */
struct pbl_spi_bus_ops {
  /** Configure the controller, leaving it disabled. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_spi_bus *bus);
  /**
   * Set the controller up for @p dev: the highest supported clock frequency up to
   * @c dev->max_hz and the mode. Called before enable(). Returns 0 or a negative errno.
   */
  int (*configure)(const struct pbl_spi_bus *bus, const struct pbl_spi_dev *dev);
  /** Enable the controller for a sequence of transfers, with the configuration last set. */
  void (*enable)(const struct pbl_spi_bus *bus);
  /** Disable the controller after a sequence. May be called from the controller's interrupt. */
  void (*disable)(const struct pbl_spi_bus *bus);
  /**
   * Optional. Power the controller up, after init() and on each runtime resume, before the other
   * operations. May block. Returns 0 or a negative errno.
   */
  int (*runtime_resume)(const struct pbl_spi_bus *bus);
  /** Optional, with runtime_resume(). Power the controller down. Returns 0 or a negative errno. */
  int (*runtime_suspend)(const struct pbl_spi_bus *bus);
  /**
   * Start a transfer. Returns 0 if pbl_spi_bus_complete() will be called, or a negative errno.
   * May be called from the controller's interrupt.
   */
  int (*start)(const struct pbl_spi_bus *bus, const struct pbl_spi_xfer *xfer);
};

/**
 * @brief Define the class state of bus @p sym, for the @c PBL_SPI_*_DEFINE() macro of a driver.
 *
 * @param sym Symbol of the bus instance.
 * @param ... Chip select GPIOs, from PBL_GPIO().
 */
#define PBL_SPI_BUS_STATE_DEFINE(sym, ...)         \
  PBL_DEVICE_STATE_DEFINE(sym);                    \
  static struct pbl_spi_bus_state sym##_spi_state; \
  static const struct pbl_gpio sym##_cs_gpios[] = {__VA_ARGS__}

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_spi_bus_class;
/** @endcond */

/**
 * @brief Initializer for the struct pbl_spi_bus of bus @p sym.
 *
 * @param sym Symbol of the bus instance, with its state defined by PBL_SPI_BUS_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 */
#define PBL_SPI_BUS_INIT(sym, _name, _parent, _ops)                                              \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_spi_bus_dev_init, _parent, &pbl_spi_bus_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_spi_state,                                                                   \
    .cs_gpios = sym##_cs_gpios,                                                                  \
    .num_cs = PBL_ARRAY_SIZE(sym##_cs_gpios),                                                    \
  }

/**
 * @brief Device init of every bus: sets the class state up, then calls the driver's init.
 *
 * @param dev Bus device.
 * @return 0 or a negative errno.
 */
int pbl_spi_bus_dev_init(const struct pbl_device *dev);

/**
 * @brief Report the outcome of the transfer in flight.
 *
 * Called by the bus driver from its interrupt handler. Starts the next transfer, or ends the
 * sequence and calls its callback.
 *
 * @param bus Bus.
 * @param status 0 or a negative errno.
 */
void pbl_spi_bus_complete(const struct pbl_spi_bus *bus, int status);

/** @} */
