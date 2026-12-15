/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_memc Memory controllers
 * @ingroup drivers
 * @brief Cores of the memory controllers that drive memories of more than one kind.
 *
 * The drivers of the memories on a controller see a memory window. A memory that powers up
 * asynchronous and reads in synchronous bursts once switched learns the burst reads of its window
 * with pbl_memc_get_burst(), switches itself, then switches its window with pbl_memc_set_burst().
 * A memory that powers down tells the controller with pbl_memc_pm_suspend(), so that the
 * controller powers its bus down once all of its memories did.
 * @{
 */

struct pbl_memc;

/** @brief Synchronous burst reads of a memory window. */
struct pbl_memc_burst {
  /** Clock rate, in Hz. */
  uint32_t hz;
  /** Data latency of the first access, in clock cycles. */
  uint8_t latency;
};

/** @brief Memory controller operations. */
struct pbl_memc_ops {
  /** Optional. Get the burst reads of the window at @p addr. Returns 0 or a negative errno. */
  int (*get_burst)(const struct pbl_memc *memc, uintptr_t addr, struct pbl_memc_burst *burst);
  /** With @c get_burst. Switch the reads of window @p addr. Returns 0 or a negative errno. */
  int (*set_burst)(const struct pbl_memc *memc, uintptr_t addr, bool enable);
  /** Optional. A memory powers down, with interrupts disabled. Returns 0 or a negative errno. */
  int (*pm_suspend)(const struct pbl_memc *memc);
  /** With @c pm_suspend. A memory powers back up, with interrupts disabled. */
  void (*pm_resume)(const struct pbl_memc *memc);
};

/** @brief Class of the devices. */
extern const struct pbl_device_class pbl_memc_class;

/** @brief A memory controller. */
struct pbl_memc {
  /** Device. */
  struct pbl_device dev;
  /** Operations, or NULL. */
  const struct pbl_memc_ops *ops;
};

/**
 * @brief Initializer for the struct pbl_memc of controller @p sym.
 *
 * @param sym Symbol of the controller, with its device state defined.
 * @param _name Name.
 * @param _init Initialization function, or NULL.
 * @param _ops Operations, or NULL.
 */
#define PBL_MEMC_INIT(sym, _name, _init, _ops)                                 \
  {                                                                            \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, _init, nullptr, &pbl_memc_class), \
    .ops = (_ops),                                                             \
  }

/**
 * @brief Get the synchronous burst reads the controller is set up for at a memory window.
 *
 * @param memc Controller.
 * @param addr CPU address of the window.
 * @param[out] burst Burst reads.
 * @retval 0 The window reads in bursts once switched with pbl_memc_set_burst().
 * @retval -ENOTSUP The window reads asynchronously only.
 */
int pbl_memc_get_burst(const struct pbl_memc *memc, uintptr_t addr, struct pbl_memc_burst *burst);

/**
 * @brief Switch the reads of a memory window between synchronous bursts and asynchronous reads.
 *
 * Windows read asynchronously until switched, as memories power up. Nothing accesses the window
 * meanwhile.
 *
 * @param memc Controller.
 * @param addr CPU address of the window.
 * @param enable Whether to read in synchronous bursts.
 * @retval 0 Switched.
 * @retval -ENOTSUP The window reads asynchronously only.
 */
int pbl_memc_set_burst(const struct pbl_memc *memc, uintptr_t addr, bool enable);

/**
 * @brief Tell the controller that a memory on it powers down until pbl_memc_pm_resume().
 *
 * The controller powers its bus down once all of its memories did, so nothing accesses the
 * memory meanwhile. Called with interrupts disabled.
 *
 * @param memc Controller.
 * @retval 0 Done.
 * @retval -ENOTSUP The controller keeps its bus up.
 */
int pbl_memc_pm_suspend(const struct pbl_memc *memc);

/**
 * @brief Tell the controller that a memory powers back up after pbl_memc_pm_suspend().
 *
 * Called with interrupts disabled.
 *
 * @param memc Controller.
 */
void pbl_memc_pm_resume(const struct pbl_memc *memc);

/** @} */
