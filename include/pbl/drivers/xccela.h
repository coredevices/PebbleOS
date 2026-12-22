/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_xccela Xccela bus
 * @ingroup drivers
 * @brief Xccela bus controllers.
 *
 * A controller drives one Xccela memory, on 8 or 16 data lines, which it maps for reads and
 * writes. The driver of the memory, which knows its mode registers and what it needs of the bus,
 * uses the controller through this interface without knowing which one it is.
 *
 * Commands, addresses and mode registers go on 8 data lines whatever the width of the bus. Times
 * are given as the memory specifies them, for the controller to turn into what its clock makes of
 * them.
 * @{
 */

struct pbl_xccela;

/** @brief What an Xccela memory needs of the bus. */
struct pbl_xccela_config {
  /** Latency of a mapped read, in clocks. */
  uint8_t read_latency;
  /** Latency of a mapped write, in clocks. */
  uint8_t write_latency;
  /** Latency of a mode register read, in clocks. */
  uint8_t reg_latency;
  /** Longest time CS may stay low, in nanoseconds. */
  uint32_t cs_low_max_ns;
  /** Shortest time CS stays high between accesses, in nanoseconds. */
  uint16_t cs_high_min_ns;
  /** Shortest time between a read and the next access, in nanoseconds. */
  uint16_t read_recovery_ns;
};

struct pbl_xccela_ops;

/** @brief Xccela bus controller. */
struct pbl_xccela {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_xccela_ops *ops;
};

/**
 * @brief Ungate the controller.
 *
 * @param bus Controller.
 * @return 0 or a negative errno.
 */
int pbl_xccela_enable(const struct pbl_xccela *bus);

/**
 * @brief Gate the controller.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller.
 */
void pbl_xccela_disable(const struct pbl_xccela *bus);

/**
 * @brief Get the bus clock rate.
 *
 * @param bus Controller.
 * @param[out] rate_hz Rate, in Hz.
 * @return 0 or a negative errno.
 */
int pbl_xccela_get_rate(const struct pbl_xccela *bus, uint32_t *rate_hz);

/**
 * @brief Set the bus up for the memory, 8 bits wide, and map the memory.
 *
 * @param bus Controller, enabled.
 * @param cfg What the memory needs of the bus.
 * @param[out] base CPU address of the memory.
 * @return 0 or a negative errno.
 */
int pbl_xccela_configure(const struct pbl_xccela *bus, const struct pbl_xccela_config *cfg,
                         uintptr_t *base);

/**
 * @brief Set the data lines of the mapped accesses.
 *
 * @param bus Controller, configured.
 * @param width Data lines, 8 or 16, as the memory is set to.
 * @return 0, or @c -EINVAL if the controller has no such width.
 */
int pbl_xccela_set_width(const struct pbl_xccela *bus, uint8_t width);

/**
 * @brief Read a mode register of the memory.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller, configured.
 * @param reg Mode register.
 * @param[out] val Value.
 * @return 0 or a negative errno.
 */
int pbl_xccela_read_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t *val);

/**
 * @brief Write a mode register of the memory.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller, configured.
 * @param reg Mode register.
 * @param val Value.
 * @return 0 or a negative errno.
 */
int pbl_xccela_write_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t val);

/**
 * @brief Send the memory the global reset command.
 *
 * @param bus Controller, configured, 8 bits wide.
 * @return 0 or a negative errno.
 */
int pbl_xccela_reset(const struct pbl_xccela *bus);

/**
 * @brief Pulse CS, which wakes a sleeping memory up.
 *
 * Callable with interrupts disabled.
 *
 * @param bus Controller, enabled.
 * @return 0 or a negative errno.
 */
int pbl_xccela_wake(const struct pbl_xccela *bus);

/** @} */
