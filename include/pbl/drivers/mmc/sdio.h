/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/**
 * @file
 * @brief SDIO cards
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/mmc.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_mmc_sdio SDIO cards
 * @ingroup drivers_mmc
 * @brief Bring up the SDIO card of an MMC host and reach the registers of its functions
 *
 * The driver of a card attaches it, which identifies it and brings its bus up, then enables the
 * functions it uses and reads and writes their registers. Every call claims the host for as
 * long as it takes.
 * @{
 */

/** @brief Functions of a card, the common function 0 included. */
#define PBL_SDIO_MAX_FUNCS 8U

/** @brief The address moves on with every byte, instead of staying on one register. */
#define PBL_SDIO_INCR PBL_BIT(0)

/** @brief An attached SDIO card. */
struct pbl_sdio_card {
  /** Host of the card. */
  const struct pbl_mmc_host *host;
  /** Manufacturer code, from the common CIS. */
  uint16_t vendor;
  /** Manufacturer's card code, from the common CIS. */
  uint16_t device;
  /** I/O functions of the card, numbered from 1. */
  uint8_t num_funcs;
  /** Card clock, in Hz. */
  uint32_t clock_hz;
  /** @cond INTERNAL_HIDDEN */
  uint16_t rca;
  bool multi_block;
  uint16_t blksz[PBL_SDIO_MAX_FUNCS];
  /** @endcond */
};

/**
 * @brief Identify the SDIO card of a host and bring its bus up.
 *
 * The card ends up selected, on as many data lines and as fast a clock as it and the host
 * share, with its functions disabled.
 *
 * @param host Host.
 * @param[out] card Card, which stays the caller's.
 * @param max_hz Highest card clock, in Hz, or 0 for the fastest.
 * @return 0, @c -ENODEV without an SDIO card, or another negative errno.
 */
int pbl_sdio_attach(const struct pbl_mmc_host *host, struct pbl_sdio_card *card, uint32_t max_hz);

/**
 * @brief Power the card of a host off.
 *
 * @param card Card.
 */
void pbl_sdio_detach(struct pbl_sdio_card *card);

/**
 * @brief Read a register.
 *
 * @param card Card.
 * @param fn Function, 0 for the common registers.
 * @param addr Register address.
 * @param[out] val Value.
 * @return 0 or a negative errno.
 */
int pbl_sdio_readb(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, uint8_t *val);

/**
 * @brief Write a register.
 *
 * @param card Card.
 * @param fn Function, 0 for the common registers.
 * @param addr Register address.
 * @param val Value.
 * @return 0 or a negative errno.
 */
int pbl_sdio_writeb(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, uint8_t val);

/**
 * @brief Read bytes from a function.
 *
 * Whole blocks of the function's block size move in block mode, if the card has it, and the
 * rest in byte mode.
 *
 * @param card Card.
 * @param fn Function.
 * @param addr Register address.
 * @param[out] buf Bytes, aligned to @ref PBL_MMC_DATA_ALIGN.
 * @param len Number of bytes, a multiple of 4.
 * @param flags 0 or @ref PBL_SDIO_INCR.
 * @return 0 or a negative errno.
 */
int pbl_sdio_read(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, void *buf, size_t len,
                  uint32_t flags);

/**
 * @brief Write bytes to a function.
 *
 * @param card Card.
 * @param fn Function.
 * @param addr Register address.
 * @param buf Bytes, aligned to @ref PBL_MMC_DATA_ALIGN.
 * @param len Number of bytes, a multiple of 4.
 * @param flags 0 or @ref PBL_SDIO_INCR.
 * @return 0 or a negative errno.
 */
int pbl_sdio_write(struct pbl_sdio_card *card, uint8_t fn, uint32_t addr, const void *buf,
                   size_t len, uint32_t flags);

/**
 * @brief Set the block size of a function.
 *
 * @param card Card.
 * @param fn Function.
 * @param blksz Block size, in bytes, a multiple of 4.
 * @return 0 or a negative errno.
 */
int pbl_sdio_set_block_size(struct pbl_sdio_card *card, uint8_t fn, uint16_t blksz);

/**
 * @brief Enable a function and wait until it is ready.
 *
 * @param card Card.
 * @param fn Function, from 1.
 * @param timeout_ms Time the function has to become ready, in ms.
 * @return 0, @c -ETIMEDOUT if it did not become ready, or another negative errno.
 */
int pbl_sdio_enable_func(struct pbl_sdio_card *card, uint8_t fn, uint32_t timeout_ms);

/**
 * @brief Disable a function.
 *
 * @param card Card.
 * @param fn Function, from 1.
 * @return 0 or a negative errno.
 */
int pbl_sdio_disable_func(struct pbl_sdio_card *card, uint8_t fn);

/**
 * @brief Let a function interrupt, or stop it.
 *
 * The interrupts of the card reach the handler given to pbl_mmc_sdio_irq_enable().
 *
 * @param card Card.
 * @param fn Function, from 1.
 * @param enable Whether the function interrupts.
 * @return 0 or a negative errno.
 */
int pbl_sdio_enable_func_irq(struct pbl_sdio_card *card, uint8_t fn, bool enable);

/** @} */
