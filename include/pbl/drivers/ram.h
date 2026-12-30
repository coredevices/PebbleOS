/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_ram RAM
 * @ingroup drivers
 * @brief Memory-mapped RAM outside the SoC's own, only powered while it has users.
 *
 * A device maps its memory at an address its driver finds out at init, see
 * pbl_ram_get_region(). Its contents are only there between pbl_ram_get() and
 * the matching pbl_ram_put(): the first user powers the memory on, and once the last one is
 * gone, the next deep sleep powers it off. While it has users, deep sleep keeps its contents.
 * What goes where in the memory is up to its user, the kernel scratch heap (see
 * @ref kernel_scratch).
 * @{
 */

struct pbl_ram;

/** @brief External RAM, behind the kernel scratch heap. */
extern const struct pbl_ram *const EXTRAM;

/**
 * @brief Get where the memory is mapped, and its size.
 *
 * @param ram Device.
 * @param[out] base CPU address of the memory.
 * @param[out] size Size of the memory, in bytes; 0 if the device is not ready.
 */
void pbl_ram_get_region(const struct pbl_ram *ram, uintptr_t *base, size_t *size);

/**
 * @brief Start using the memory, powering it on if it is off.
 *
 * Its contents are undefined if it had no user. Not callable from interrupts.
 *
 * @param ram Device.
 * @return 0, @c -ENODEV if the device is not ready, or the error powering it on.
 */
int pbl_ram_get(const struct pbl_ram *ram);

/**
 * @brief Stop using the memory.
 *
 * Without users, the next deep sleep powers it off.
 *
 * @param ram Device.
 */
void pbl_ram_put(const struct pbl_ram *ram);

/**
 * @brief Prepare the memory for deep sleep.
 *
 * Called by the SoC on deep sleep entry, with interrupts disabled: the memory is retained if it
 * has users, and powered off otherwise. On error the memory is left on, and deep sleep must not be
 * entered.
 *
 * @param ram Device.
 * @return 0, or the error of the device.
 */
int pbl_ram_suspend(const struct pbl_ram *ram);

/**
 * @brief Bring the memory back after deep sleep.
 *
 * Called by the SoC on deep sleep exit, with interrupts disabled. On error the contents of a
 * memory with users are lost.
 *
 * @param ram Device.
 * @return 0, or the error of the device.
 */
int pbl_ram_resume(const struct pbl_ram *ram);

/**
 * @brief Let the memory settle before the CPU stops its clocks.
 *
 * Called by the SoC before a clock-stopping idle state other than deep sleep, with interrupts
 * disabled. On error the clocks must not be stopped.
 *
 * @param ram Device.
 * @return 0, or the error of the device.
 */
int pbl_ram_quiesce(const struct pbl_ram *ram);

/** @} */
