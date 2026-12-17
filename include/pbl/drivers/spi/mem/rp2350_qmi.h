/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/spi/mem/driver.h>

/**
 * @defgroup drivers_spi_mem_rp2350_qmi RP2350 QMI
 * @ingroup drivers_spi_mem
 * @brief @ref drivers_spi_mem controller driver for the RP2350 QMI.
 *
 * Operations run in QMI direct mode using the TX/RX FIFOs with interrupts
 * disabled when executing from flash. The memory-mapped window exposes the
 * external flash at @c mem_base using the read format configured via
 * @c dirmap_create().
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_spi_mem_rp2350_qmi;

struct pbl_spi_mem_rp2350_qmi_data {
  const struct pbl_spi_mem_rp2350_qmi *qmi;
  struct pbl_clk_notifier clk_nb;
  uint32_t direct_csr;
  uint32_t deselect_cyc;
  uint32_t m0_rfmt;
  uint32_t m0_rcmd;
  uint32_t m0_timing;
  bool dirmap_ready;
  bool started;
};
/** @endcond */

/** @brief RP2350 QMI SPI memory controller. */
struct pbl_spi_mem_rp2350_qmi {
  /** Controller. */
  struct pbl_spi_mem mem;
  /** QMI register base address. */
  uintptr_t base;
  /** Memory-mapped XIP window base address. */
  uintptr_t mem_base;
  /** Memory-mapped XIP window size, in bytes. */
  size_t mem_size;
  /** XIP cache maintenance aperture base address. */
  uintptr_t maint_base;
  /** System clock supplying the QMI. */
  struct pbl_clk clk;
  /** Highest bus clock, in Hz, or 0 to keep the boot divider. */
  uint32_t max_hz;
  /** Runtime data. */
  struct pbl_spi_mem_rp2350_qmi_data *data;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_spi_mem_ops pbl_spi_mem_rp2350_qmi_ops;

#define PBL_SPI_MEM_RP2350_QMI_XIP(_mem_base, _mem_size)                                   \
  (((CONFIG_FLASH_BASE >= (_mem_base)) && (CONFIG_FLASH_BASE - (_mem_base) < (_mem_size))) \
       ? PBL_SPI_MEM_XIP                                                                   \
       : 0U)
/** @endcond */

/**
 * @brief Define an RP2350 QMI SPI memory controller.
 *
 * @param sym Symbol of the controller.
 * @param _name Name.
 * @param _base QMI register base address.
 * @param _mem_base Memory-mapped XIP window base address.
 * @param _mem_size Memory-mapped XIP window size, in bytes.
 * @param _maint_base XIP cache maintenance aperture base address.
 * @param _clk System clock supplying the QMI.
 * @param _max_hz Highest bus clock, in Hz, or 0 to keep the boot divider.
 */
#define PBL_SPI_MEM_RP2350_QMI_DEFINE(sym, _name, _base, _mem_base, _mem_size, _maint_base, _clk, \
                                      _max_hz)                                                    \
  PBL_SPI_MEM_STATE_DEFINE(sym);                                                                  \
  static struct pbl_spi_mem_rp2350_qmi_data sym##_data;                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_spi_mem_rp2350_qmi, struct pbl_spi_mem, mem) = {            \
    .mem = PBL_SPI_MEM_INIT(sym, _name, nullptr, &pbl_spi_mem_rp2350_qmi_ops,                     \
                            PBL_SPI_MEM_RP2350_QMI_XIP(_mem_base, _mem_size)),                    \
    .base = (_base),                                                                              \
    .mem_base = (_mem_base),                                                                      \
    .mem_size = (_mem_size),                                                                      \
    .maint_base = (_maint_base),                                                                  \
    .clk = _clk,                                                                                  \
    .max_hz = (_max_hz),                                                                          \
    .data = &sym##_data,                                                                          \
  }

/** @} */
