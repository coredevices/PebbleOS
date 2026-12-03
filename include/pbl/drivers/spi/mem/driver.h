/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/spi/mem.h>

/**
 * @defgroup drivers_spi_mem_driver SPI memory controller drivers
 * @ingroup drivers_spi_mem
 * @brief Interface for SPI memory controller drivers.
 *
 * A driver embeds a struct pbl_spi_mem in its instance, sets it up with
 * PBL_SPI_MEM_STATE_DEFINE() and PBL_SPI_MEM_INIT(), and implements the
 * struct pbl_spi_mem_ops the class calls.
 * @{
 */

/** @brief Controller driver operations. */
struct pbl_spi_mem_ops {
  /** Optional. Bring the controller up. Returns 0 or a negative errno. */
  int (*init)(const struct pbl_spi_mem *mem);
  /** Check whether the controller can run @p op. */
  bool (*supports_op)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op);
  /** Optional. Reduce the data of @p op to what one run carries. Returns 0 or a negative errno. */
  int (*adjust_op_size)(const struct pbl_spi_mem *mem, struct pbl_spi_mem_op *op);
  /** Run a supported operation. Returns 0 or a negative errno. */
  int (*exec_op)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op);
  /**
   * Optional, required with @ref PBL_SPI_MEM_XIP. Run @p op, then @p status until its first data
   * byte masked with @p mask equals @p match, letting nothing else reach the memory in between.
   * With @p susp, the controller may suspend the operation meanwhile to serve interrupts. Returns
   * 0 or a negative errno.
   */
  int (*poll_status)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op,
                     const struct pbl_spi_mem_op *status, uint8_t mask, uint8_t match,
                     const struct pbl_spi_mem_suspend *susp);
  /**
   * Optional. Set up a memory-mapped read window for @p desc, reducing @c desc->length to what
   * the controller maps. Returns 0, or @c -ENOTSUP to fall back to operations.
   */
  int (*dirmap_create)(const struct pbl_spi_mem *mem, struct pbl_spi_mem_dirmap *desc);
  /** With @c dirmap_create. Read through the window. Returns 0 or a negative errno. */
  int (*dirmap_read)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_dirmap *desc,
                     uint32_t offs, void *buf, size_t len);
  /** Optional, with @c dirmap_create. Drop cached copies of a range of the window. */
  void (*dirmap_invalidate)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_dirmap *desc,
                            uint32_t offs, size_t len);
  /**
   * Optional. Run @p pm->enter, if @p pm is not NULL, power the controller down, call @p fn, then
   * undo it all, with interrupts disabled. With @ref PBL_SPI_MEM_XIP the memory is unreadable in
   * between: nothing but @p fn may run from it, and @p pm must be in RAM.
   */
  void (*power_down)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_pm *pm,
                     pbl_spi_mem_pm_fn_t fn, void *arg);
  /**
   * Optional, not with @ref PBL_SPI_MEM_XIP. Run @p pm->enter, if @p pm is not NULL, and power
   * the controller down until @c pm_resume, with interrupts disabled. Returns 0, @c -EBUSY
   * while a transfer is in progress, or @c -ENOTSUP for commands the controller cannot run then.
   */
  int (*pm_suspend)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_pm *pm);
  /** With @c pm_suspend. Power the controller back up and run @p pm->exit. */
  void (*pm_resume)(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_pm *pm);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_spi_mem_state {
  bool polling;
};

extern const struct pbl_device_class pbl_spi_mem_class;
int pbl_spi_mem_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the class state of controller @p sym, for the @c PBL_SPI_MEM_*_DEFINE() macro of
 * a driver.
 *
 * @param sym Symbol of the controller instance.
 */
#define PBL_SPI_MEM_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);       \
  static struct pbl_spi_mem_state sym##_spi_mem_state

/**
 * @brief Initializer for the struct pbl_spi_mem of controller @p sym.
 *
 * @param sym Symbol of the controller instance, with its state defined by
 * PBL_SPI_MEM_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, as the memory controller the function is part of, or NULL.
 * @param _ops Driver operations.
 * @param _flags Flags, @c PBL_SPI_MEM_*.
 */
#define PBL_SPI_MEM_INIT(sym, _name, _parent, _ops, _flags)                                      \
  {                                                                                              \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_spi_mem_dev_init, _parent, &pbl_spi_mem_class), \
    .ops = (_ops),                                                                               \
    .state = &sym##_spi_mem_state,                                                               \
    .flags = (_flags),                                                                           \
  }

/**
 * @brief Check whether the controller polls for completion, for drivers.
 *
 * @param mem Controller.
 * @return True if polling.
 */
static inline bool pbl_spi_mem_is_polling(const struct pbl_spi_mem *mem) {
  return mem->state->polling;
}

/** @} */
