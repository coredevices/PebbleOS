/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/flash/driver.h>
#include <pbl/drivers/flash/nor.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/spi/mem.h>
#include <pbl/util/size.h>

/**
 * @defgroup drivers_flash_spi_nor SPI NOR
 * @ingroup drivers_flash
 * @brief @ref drivers_flash driver for a JEDEC NOR part on a @ref drivers_spi_mem controller.
 *
 * The part is identified by its JEDEC ID among the parts linked in, see @ref drivers_flash_nor, and
 * fails to initialize when it is none of them. It is described by its SFDP tables (JESD216): size,
 * page size, erase types and times, read modes and 4-byte address opcodes. The part description
 * fills in what SFDP does not cover (OTP organization, status register layout and latencies) and
 * stands in for SFDP on parts without it. The widest read and program modes both the part and the
 * controller support are used. Parts over 16 MiB are driven with 4-byte address opcodes when both
 * support them, which leaves the part in its power-on 3-byte address mode; otherwise the part is
 * put in 4-byte address mode, and taken out of it by pbl_flash_stop().
 *
 * Reads go through the controller's memory-mapped window when it has one, and through operations
 * beyond it. On a @ref PBL_SPI_MEM_XIP controller the part is not reset, the state the boot code
 * left is adopted, and programs and erases return once the part is readable again. Addresses
 * start at the base the board gives, e.g. where the controller maps the part.
 *
 * The user OTP area is made of the part's security registers, laid out in cells:
 *
 * @code{.c}
 * PBL_FLASH_SPI_NOR_DEFINE(s_flash, "flash", &s_qspi, nullptr, 4, 4, 1,
 *                          PBL_FLASH_OTP_CELL("serial-number", 0x20, 32));
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_flash_spi_nor_data {
  const struct pbl_flash_nor_part *part;
  struct pbl_flash_geometry geometry;
  struct pbl_flash_otp_info otp;
  struct pbl_spi_mem_dirmap dirmap;
  struct pbl_spi_mem_pm pm;
  struct pbl_spi_mem_suspend susp;
  uint8_t addr_nbytes;
  uint8_t reg_addr_nbytes;
  uint8_t qer;
  uint8_t pp_opcode;
  uint8_t pp_data_width;
  uint8_t sector_opcode;
  uint8_t subsector_opcode;
  bool en4b;
  bool ex4b_wren;
  bool initialized;
};
/** @endcond */

/** @brief NOR flash on a SPI memory controller. */
struct pbl_flash_spi_nor {
  /** Flash. */
  struct pbl_flash flash;
  /** Driver state. */
  struct pbl_flash_spi_nor_data *data;
  /** Controller. */
  const struct pbl_spi_mem *bus;
  /** Supply, or NULL. */
  const struct pbl_regulator *vcc;
  /** Parts wired in parallel, each holding one byte of every group of this many, 1 for one part. */
  uint8_t parallel;
  /** Data lines the part reads on, at most. */
  uint8_t rx_width;
  /** Data lines the part is programmed on, at most. */
  uint8_t tx_width;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_flash_ops pbl_flash_spi_nor_ops;
/** @endcond */

/**
 * @brief Number of parts wired in parallel, from one argument each.
 */
#define PBL_FLASH_SPI_NOR_PARALLEL(...) ((uint8_t)sizeof((uint8_t[]){__VA_ARGS__}))

/**
 * @brief Define a NOR flash on a SPI memory controller.
 *
 * @param sym Symbol of the flash.
 * @param _name Name.
 * @param _bus Controller, a struct pbl_spi_mem.
 * @param _vcc Supply, a struct pbl_regulator, or NULL.
 * @param _rx_width Data lines the part reads on, at most.
 * @param _tx_width Data lines the part is programmed on, at most.
 * @param _parallel Parts wired in parallel, 1 for one part.
 * @param ... OTP cells, from PBL_FLASH_OTP_CELL(), if any.
 */
#define PBL_FLASH_SPI_NOR_DEFINE(sym, _name, _bus, _vcc, _rx_width, _tx_width, _parallel, ...) \
  PBL_FLASH_STATE_DEFINE(sym);                                                                 \
  static struct pbl_flash_spi_nor_data sym##_data;                                             \
  __VA_OPT__(static const struct pbl_flash_otp_cell sym##_otp_cells[] = {__VA_ARGS__};)        \
  static const struct pbl_flash_otp_layout sym##_otp_layout = {                                \
    __VA_OPT__(.cells = sym##_otp_cells, .num_cells = PBL_ARRAY_SIZE(sym##_otp_cells))         \
  };                                                                                           \
  PBL_DEVICE_INSTANCE(sym, struct pbl_flash_spi_nor, struct pbl_flash, flash) = {              \
    .flash = PBL_FLASH_INIT(sym, _name, &(_bus)->dev, &pbl_flash_spi_nor_ops,                  \
                            &sym##_data.geometry, &sym##_data.otp, &sym##_otp_layout),         \
    .data = &sym##_data,                                                                       \
    .bus = (_bus),                                                                             \
    .vcc = (_vcc),                                                                             \
    .parallel = (_parallel),                                                                   \
    .rx_width = (_rx_width),                                                                   \
    .tx_width = (_tx_width),                                                                   \
  }

/** @} */
