/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_hyperbus HyperBus
 * @ingroup drivers
 * @brief HyperBus controllers.
 *
 * A controller drives one HyperBus memory, which it maps for reads and writes. The driver of
 * the memory, which knows its registers and what it needs of the bus, uses the controller
 * through this interface without knowing which one it is.
 *
 * Register addresses are HyperBus word addresses in the register space, and values are as the
 * memory documents them. Times are given as the memory specifies them, for the controller to
 * turn into what its clock makes of them.
 * @{
 */

struct pbl_hyperbus;

/** @brief What a HyperBus memory needs of the bus. */
struct pbl_hyperbus_config {
  /** Latency, in clocks. */
  uint8_t latency;
  /** Longest time CS may stay low, in nanoseconds. */
  uint32_t cs_low_max_ns;
  /** Shortest time CS stays high between accesses, in nanoseconds. */
  uint16_t cs_high_min_ns;
  /** Shortest time between a read and the next access, in nanoseconds. */
  uint16_t read_recovery_ns;
};

struct pbl_hyperbus_ops;

/** @brief HyperBus controller. */
struct pbl_hyperbus {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_hyperbus_ops *ops;
};

/**
 * @brief Ungate the controller.
 *
 * @param bus Controller.
 * @return 0 or a negative errno.
 */
int pbl_hyperbus_enable(const struct pbl_hyperbus *bus);

/**
 * @brief Gate the controller.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller.
 */
void pbl_hyperbus_disable(const struct pbl_hyperbus *bus);

/**
 * @brief Get the bus clock rate.
 *
 * @param bus Controller.
 * @param[out] rate_hz Rate, in Hz.
 * @return 0 or a negative errno.
 */
int pbl_hyperbus_get_rate(const struct pbl_hyperbus *bus, uint32_t *rate_hz);

/**
 * @brief Set the bus up for the memory and map the memory.
 *
 * @param bus Controller, enabled.
 * @param cfg What the memory needs of the bus.
 * @param[out] base CPU address of the memory.
 * @return 0 or a negative errno.
 */
int pbl_hyperbus_configure(const struct pbl_hyperbus *bus, const struct pbl_hyperbus_config *cfg,
                           uintptr_t *base);

/**
 * @brief Read a register of the memory.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller, configured.
 * @param addr Word address in the register space.
 * @param[out] val Value.
 * @return 0 or a negative errno.
 */
int pbl_hyperbus_read_reg(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t *val);

/**
 * @brief Write a register of the memory.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller, enabled.
 * @param addr Word address in the register space.
 * @param val Value.
 * @return 0 or a negative errno.
 */
int pbl_hyperbus_write_reg(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t val);

/**
 * @brief Pulse CS, which wakes a sleeping memory up.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller, enabled.
 * @return 0 or a negative errno.
 */
int pbl_hyperbus_wake(const struct pbl_hyperbus *bus);

/** @} */
