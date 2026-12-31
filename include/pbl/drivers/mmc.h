/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/kernel/cache.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_mmc MMC host
 * @ingroup drivers
 * @brief MMC host controllers, which send commands and move data blocks to SD and MMC cards.
 *
 * A host sends one command at a time, with an optional data transfer of whole blocks, at the
 * clock, bus width and power its I/O settings give. The protocol of the card behind it, from
 * its identification to its block reads and writes, is up to the user, which claims the host
 * for every sequence of commands that must not interleave with another user's:
 *
 * @code{.c}
 * struct pbl_mmc_cmd cmd = {
 *   .opcode = 17,
 *   .arg = sector,
 *   .flags = PBL_MMC_RSP_R1,
 * };
 * const struct pbl_mmc_data data = {
 *   .buf = buf,
 *   .blksz = 512U,
 *   .blocks = 1U,
 * };
 *
 * ret = pbl_mmc_claim(host);
 * if (ret == 0) {
 *   ret = pbl_mmc_request(host, &cmd, &data);
 *   pbl_mmc_release(host);
 * }
 * @endcode
 *
 * A host knows whether a card is in its slot from a card detect pin, or from the controller
 * itself: pbl_mmc_get_cd() tells, and the listeners added with pbl_mmc_add_listener() hear of
 * its changes. A host with @ref PBL_MMC_CAP_NEEDS_POLL cannot tell, so its user looks for a card
 * from time to time.
 * @{
 */

/** @brief Response present. */
#define PBL_MMC_RSP_PRESENT PBL_BIT(0)
/** @brief 136-bit response. */
#define PBL_MMC_RSP_136 PBL_BIT(1)
/** @brief Response with a valid CRC. */
#define PBL_MMC_RSP_CRC PBL_BIT(2)
/** @brief The card signals busy on DAT0 after the response. */
#define PBL_MMC_RSP_BUSY PBL_BIT(3)
/** @brief Response carrying the index of the command. */
#define PBL_MMC_RSP_OPCODE PBL_BIT(4)

/** @brief No response. */
#define PBL_MMC_RSP_NONE 0U
/** @brief R1, the card status. */
#define PBL_MMC_RSP_R1 (PBL_MMC_RSP_PRESENT | PBL_MMC_RSP_CRC | PBL_MMC_RSP_OPCODE)
/** @brief R1b, the card status, then busy. */
#define PBL_MMC_RSP_R1B (PBL_MMC_RSP_R1 | PBL_MMC_RSP_BUSY)
/** @brief R2, the CID or CSD register. */
#define PBL_MMC_RSP_R2 (PBL_MMC_RSP_PRESENT | PBL_MMC_RSP_136 | PBL_MMC_RSP_CRC)
/** @brief R3, the OCR register. */
#define PBL_MMC_RSP_R3 PBL_MMC_RSP_PRESENT
/** @brief R6, the published relative card address. */
#define PBL_MMC_RSP_R6 PBL_MMC_RSP_R1
/** @brief R7, the card interface condition. */
#define PBL_MMC_RSP_R7 PBL_MMC_RSP_R1

/** @brief The host supports the SD high-speed timing. */
#define PBL_MMC_CAP_SD_HIGHSPEED PBL_BIT(0)
/** @brief The card cannot be removed. */
#define PBL_MMC_CAP_NONREMOVABLE PBL_BIT(1)
/** @brief The host cannot tell whether a card is present: its user polls for one. */
#define PBL_MMC_CAP_NEEDS_POLL PBL_BIT(2)
/** @brief The host signals the interrupt of an SDIO card. */
#define PBL_MMC_CAP_SDIO_IRQ PBL_BIT(3)
/**
 * @brief The host talks to the card in its SPI mode.
 *
 * The user identifies the card with the commands of that mode. The host gives the outcome of the
 * others as outside of it: a card status in @c resp[0], built from the shorter one of the SPI mode,
 * with the ready flag set and the state idle or transfer, and @c -ETIMEDOUT for a command the card
 * does not know. It waits for the card to program its writes, and ends the ones of several blocks
 * itself.
 */
#define PBL_MMC_CAP_SPI PBL_BIT(4)
/** The card may be powered off while it is not used. */
#define PBL_MMC_CAP_POWER_OFF_CARD PBL_BIT(5)

/** @brief Alignment of the blocks a command moves: hosts may move them by DMA. */
#define PBL_MMC_DATA_ALIGN ((PBL_DCACHE_LINE_SIZE > 4U) ? PBL_DCACHE_LINE_SIZE : 4U)

/** @brief A command. */
struct pbl_mmc_cmd {
  /** Command index. */
  uint8_t opcode;
  /** Argument. */
  uint32_t arg;
  /** Response type, a @c PBL_MMC_RSP_* value. */
  uint32_t flags;
  /**
   * Response, filled by the host: the 32 bits after the command index in @c resp[0], or for a
   * 136-bit response its bits 127 to 0 from @c resp[0] to @c resp[3], without the CRC.
   */
  uint32_t resp[4];
};

/** @brief Data blocks moved by a command. */
struct pbl_mmc_data {
  /** Blocks read or written, aligned to @ref PBL_MMC_DATA_ALIGN. */
  void *buf;
  /** Size of a block, in bytes, a multiple of 4. */
  uint32_t blksz;
  /** Number of blocks, at most the host's @ref pbl_mmc_caps.max_blocks. */
  uint32_t blocks;
  /** Whether the blocks go to the card. */
  bool write;
};

/** @brief I/O settings of a host. */
struct pbl_mmc_ios {
  /** Card clock, in Hz: the highest the host gives up to it, or 0 to stop it. */
  uint32_t clock_hz;
  /** Data lines, 1, 4 or 8, at most @ref pbl_mmc_caps.bus_width. */
  uint8_t bus_width;
  /** Whether the card is powered. */
  bool power;
};

/** @brief What a host supports. */
struct pbl_mmc_caps {
  /** Highest card clock, in Hz. */
  uint32_t max_hz;
  /** Data lines wired to the card: 1, 4 or 8. */
  uint8_t bus_width;
  /** Most blocks one command moves. */
  uint32_t max_blocks;
  /** @c PBL_MMC_CAP_* flags. */
  uint32_t flags;
};

struct pbl_mmc_host;

/** @brief Listener of the card detect changes of a host. */
struct pbl_mmc_listener {
  /**
   * A card may have been inserted or removed. Called from the system work queue once the card
   * detect has stayed unchanged for its debounce time, with the host not claimed.
   */
  void (*card_detect_changed)(const struct pbl_mmc_host *host, struct pbl_mmc_listener *listener);
  /** @cond INTERNAL_HIDDEN */
  struct pbl_mmc_listener *next;
  /** @endcond */
};

/**
 * @brief Handler of the interrupt of an SDIO card.
 *
 * Called from interrupt context, with the card interrupt masked until pbl_mmc_sdio_irq_ack().
 *
 * @param host Host.
 * @param arg Argument given to pbl_mmc_sdio_irq_enable().
 */
typedef void (*pbl_mmc_sdio_irq_handler_t)(const struct pbl_mmc_host *host, void *arg);

/**
 * @brief Get what a host supports.
 *
 * @param host Host.
 * @param[out] caps Highest clock, bus width, most blocks per command and flags.
 */
void pbl_mmc_get_caps(const struct pbl_mmc_host *host, struct pbl_mmc_caps *caps);

/**
 * @brief Get whether a card is in the slot of a host.
 *
 * @param host Host.
 * @return 1 with a card, 0 without, @c -ENOSYS if the host cannot tell, or another negative
 *         errno.
 */
int pbl_mmc_get_cd(const struct pbl_mmc_host *host);

/**
 * @brief Save the current the pull-up of a card detect pin takes with a card in the slot.
 *
 * While saving, the pull is only on during pbl_mmc_get_cd() and the listeners do not hear of
 * changes: the user of the host looks for them. Call it with the host claimed.
 *
 * @param host Host.
 * @param on true to save.
 * @return 0, @c -ENOTSUP if the host has no card detect pin with a pull, or another negative
 *         errno.
 */
int pbl_mmc_set_cd_saving(const struct pbl_mmc_host *host, bool on);

/**
 * @brief Add a listener of the card detect changes of a host.
 *
 * @param host Host.
 * @param listener Listener, which stays the caller's.
 */
void pbl_mmc_add_listener(const struct pbl_mmc_host *host, struct pbl_mmc_listener *listener);

/**
 * @brief Claim a host, for a sequence of commands no other user interleaves with.
 *
 * @param host Host.
 * @return 0, or @c -ENODEV if the host is not ready.
 */
int pbl_mmc_claim(const struct pbl_mmc_host *host);

/**
 * @brief Release a claimed host.
 *
 * @param host Host.
 */
void pbl_mmc_release(const struct pbl_mmc_host *host);

/**
 * @brief Change the I/O settings of a claimed host.
 *
 * @param host Host.
 * @param ios Clock, bus width and power.
 * @return 0, @c -EINVAL for a bus width the host does not have, or a negative errno from the
 *         driver.
 */
int pbl_mmc_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios);

/**
 * @brief Send a command to the card of a claimed host and wait for its outcome.
 *
 * The call returns with the response, and after the blocks of a write have been sent: a card
 * still busy after a @ref PBL_MMC_RSP_BUSY command or programming a write is waited for by
 * polling its status.
 *
 * @param host Host.
 * @param cmd Command, whose response is filled in.
 * @param data Blocks moved by the command, or NULL.
 * @return 0, @c -EINVAL for blocks the host cannot move, @c -ETIMEDOUT if the card did not
 *         answer, @c -EILSEQ for a CRC error, or another negative errno from the driver.
 */
int pbl_mmc_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                    const struct pbl_mmc_data *data);

/**
 * @brief Have a host signal the interrupt of its SDIO card.
 *
 * The interrupt is the level of a data line: once signalled it stays masked until the handler's
 * owner has served the card and calls pbl_mmc_sdio_irq_ack().
 *
 * @param host Host.
 * @param handler Handler, or NULL to stop.
 * @param arg Argument of the handler.
 * @return 0, or @c -ENOTSUP if the host lacks @ref PBL_MMC_CAP_SDIO_IRQ.
 */
int pbl_mmc_sdio_irq_enable(const struct pbl_mmc_host *host, pbl_mmc_sdio_irq_handler_t handler,
                            void *arg);

/**
 * @brief Unmask the card interrupt a host has signalled.
 *
 * @param host Host.
 */
void pbl_mmc_sdio_irq_ack(const struct pbl_mmc_host *host);

/** @} */
