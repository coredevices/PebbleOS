/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>

// Program and erase units of the NOR parts in use, for sizes known at build time
#define PAGE_SIZE_BYTES (0x100)

#define SECTOR_SIZE_BYTES (0x10000)
#define SECTOR_ADDR_MASK  (~(SECTOR_SIZE_BYTES - 1))

#define SUBSECTOR_SIZE_BYTES (0x1000)
#define SUBSECTOR_ADDR_MASK  (~(SUBSECTOR_SIZE_BYTES - 1))

/**
 * @defgroup drivers_flash Flash
 * @ingroup drivers
 * @brief Flash class, for NOR flash and for memories that need no erase, as RRAM.
 *
 * A flash is a struct pbl_flash device. Addresses are offsets from its first byte, wherever the
 * SoC maps it. On NOR flash, writes only clear bits, so the target range must be erased first.
 * Erases work on whole subsectors: the class erases a range with as few sector and subsector
 * erases as it can, skipping the blank ones.
 *
 * A flash with @ref PBL_FLASH_NO_ERASE, as RRAM, writes any data over any data. Erasing it only
 * fills the range with the erased value, at the cost of a write, for code that needs to find it
 * blank: code that erases only to write again checks pbl_flash_needs_erase() and skips the erase.
 * Its writes program whole units of @c write_size bytes, so writing a part of one wears all of it.
 *
 * @code{.c}
 * static void prv_erased(int status, void *arg) {
 *   // Runs on the high priority system work queue: keep it short
 * }
 *
 * ret = pbl_flash_erase(FLASH, addr, len);
 * if (ret != 0) {
 *   return ret;
 * }
 *
 * ret = pbl_flash_write(FLASH, addr, data, sizeof(data));
 * if (ret != 0) {
 *   return ret;
 * }
 *
 * ret = pbl_flash_erase_async(FLASH, other_addr, other_len, prv_erased, nullptr);
 * @endcode
 *
 * Calls are serialized per device and must not be issued from ISRs. A read or write issued while
 * an erase is in progress suspends the erase, if the driver can, and the class resumes it shortly
 * after. Only one erase runs at a time: starting another one blocks until the first is done.
 *
 * Calls return 0 or a negative errno: @c -EINVAL for a range outside the flash or an unaligned
 * erase, @c -EACCES for a write or erase in the protected range and @c -ENODEV if the flash is
 * not ready. A hardware failure while reading, writing or erasing is fatal.
 *
 * After pbl_flash_coredump_init() the class runs without OS services: no locking, no timers, no
 * sleeping, and erases are synchronous. That is not reversible.
 * @{
 */

struct pbl_flash;

/**
 * @brief Completion callback of pbl_flash_erase_async().
 *
 * Runs on @ref pbl_sys_workq_high, or from the caller if there is nothing to erase, with no lock
 * held:
 * it may start another erase.
 *
 * @param status 0 or a negative errno.
 * @param arg Callback argument.
 */
typedef void (*pbl_flash_erase_cb_t)(int status, void *arg);

/** @brief The flash writes any data over any data, and needs no erase. */
#define PBL_FLASH_NO_ERASE (1U << 0)

/** @brief Flash geometry. */
struct pbl_flash_geometry {
  /** Size, in bytes. */
  uint32_t size;
  /** Program page size, in bytes. */
  uint32_t page_size;
  /** Unit the flash programs at once, in bytes, or 0 for single bytes. */
  uint32_t write_size;
  /** Flags, @c PBL_FLASH_*. */
  uint32_t flags;
  /** Large erase unit, in bytes. */
  uint32_t sector_size;
  /** Small erase unit, in bytes. */
  uint32_t subsector_size;
  /** Typical sector erase time, to pace erase polling. */
  uint16_t sector_erase_ms;
  /** Typical subsector erase time, to pace erase polling. */
  uint16_t subsector_erase_ms;
};

/** @brief Organization of the user one-time programmable (OTP) area. */
struct pbl_flash_otp_info {
  /** Size of each region, in bytes. */
  uint32_t region_len;
  /** Number of regions, 0 without OTP. */
  uint8_t n_regions;
};

/** @brief A named range of the OTP area. */
struct pbl_flash_otp_cell {
  /** Name. */
  const char *name;
  /** Offset in the OTP area. */
  uint32_t offset;
  /** Size, in bytes. */
  uint32_t len;
};

/** @brief Named ranges of the OTP area, as laid out by the board. */
struct pbl_flash_otp_layout {
  /** Cells. */
  const struct pbl_flash_otp_cell *cells;
  /** Number of cells. */
  uint8_t num_cells;
};

/** @brief Initializer for a struct pbl_flash_otp_cell. */
#define PBL_FLASH_OTP_CELL(_name, _offset, _len) \
  {.name = (_name), .offset = (_offset), .len = (_len)}

/** @brief Function run while the flash is powered down, see pbl_flash_power_down(). */
typedef void (*pbl_flash_pm_fn_t)(void *arg);

/** @brief The board's storage flash. */
extern const struct pbl_flash *const FLASH;

/**
 * @brief Get the geometry of a flash.
 *
 * @param flash Flash.
 * @return Its geometry.
 */
const struct pbl_flash_geometry *pbl_flash_get_geometry(const struct pbl_flash *flash);

/**
 * @brief Check whether a flash must be erased before data is written over data.
 * @param flash Flash.
 * @return False with @ref PBL_FLASH_NO_ERASE.
 */
bool pbl_flash_needs_erase(const struct pbl_flash *flash);

/**
 * @brief Read data.
 *
 * @param flash Flash.
 * @param addr Address.
 * @param[out] buf Buffer.
 * @param len Number of bytes.
 * @return 0 or a negative errno.
 */
int pbl_flash_read(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len);

/**
 * @brief Program data into an erased range, or over any data without pbl_flash_needs_erase().
 *
 * @param flash Flash.
 * @param addr Address.
 * @param buf Data.
 * @param len Number of bytes.
 * @return 0 or a negative errno.
 */
int pbl_flash_write(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len);

/**
 * @brief Erase a range.
 *
 * Feeds the caller's task watchdog while it waits, unless a single erase unit takes unreasonably
 * long.
 *
 * @param flash Flash.
 * @param addr Address, aligned to a subsector.
 * @param len Number of bytes, rounded up to a subsector.
 * @return 0 or a negative errno.
 */
int pbl_flash_erase(const struct pbl_flash *flash, uint32_t addr, size_t len);

/**
 * @brief Erase a range, returning once the erase has started.
 *
 * @param flash Flash.
 * @param addr Address, aligned to a subsector.
 * @param len Number of bytes, rounded up to a subsector.
 * @param cb Completion callback.
 * @param arg Callback argument.
 * @return 0 if @p cb will be called, or a negative errno.
 */
int pbl_flash_erase_async(const struct pbl_flash *flash, uint32_t addr, size_t len,
                          pbl_flash_erase_cb_t cb, void *arg);

/**
 * @brief Check whether a range is erased.
 *
 * @param flash Flash.
 * @param addr Address.
 * @param len Number of bytes.
 * @return True if the flash is ready and every byte reads as erased.
 */
bool pbl_flash_is_erased(const struct pbl_flash *flash, uint32_t addr, size_t len);

/**
 * @brief Refuse writes and erases in a range, replacing the previous one.
 *
 * @param flash Flash.
 * @param addr Address.
 * @param len Number of bytes.
 * @return 0 or a negative errno.
 */
int pbl_flash_protect(const struct pbl_flash *flash, uint32_t addr, size_t len);

/**
 * @brief Allow writes and erases everywhere.
 *
 * @param flash Flash.
 * @return 0 or a negative errno.
 */
int pbl_flash_unprotect(const struct pbl_flash *flash);

/**
 * @brief Permanently protect a range against writes and erases until reboot.
 *
 * Unlike pbl_flash_protect(), this range is not cleared by pbl_flash_unprotect().
 *
 * @param flash Flash.
 * @param addr First byte of the range.
 * @param len Size in bytes.
 * @retval 0 On success.
 * @retval -EINVAL If the range is outside the flash.
 */
int pbl_flash_lock_range(const struct pbl_flash *flash, uint32_t addr, size_t len);

/**
 * @brief Wait for the erase in progress, if any, and return the hardware to the state the boot
 * code expects, before a reset.
 *
 * The flash then refuses every call with @c -ENODEV, until pbl_flash_coredump_init().
 *
 * @param flash Flash.
 */
void pbl_flash_stop(const struct pbl_flash *flash);

/**
 * @brief Re-initialize the flash for use from a fault handler.
 *
 * @param flash Flash.
 * @return 0 or a negative errno.
 */
int pbl_flash_coredump_init(const struct pbl_flash *flash);

/**
 * @brief Power the flash down while a function runs, with interrupts disabled.
 *
 * The flash stays powered while an erase is in progress, but @p fn always runs. When the CPU
 * executes from the flash, @p fn must run from RAM.
 *
 * @param flash Flash.
 * @param fn Function to run.
 * @param arg Argument of @p fn.
 */
void pbl_flash_power_down(const struct pbl_flash *flash, pbl_flash_pm_fn_t fn, void *arg);

/**
 * @brief Power the flash down until pbl_flash_pm_resume(), with interrupts disabled.
 *
 * For a flash the CPU does not execute from, see pbl_flash_power_down() otherwise.
 *
 * @param flash Flash.
 * @retval 0 Powered down.
 * @retval -EBUSY An erase or a transfer is in progress.
 * @retval -ENOTSUP The driver cannot.
 */
int pbl_flash_pm_suspend(const struct pbl_flash *flash);

/**
 * @brief Power the flash back up after pbl_flash_pm_suspend().
 *
 * @param flash Flash.
 */
void pbl_flash_pm_resume(const struct pbl_flash *flash);

/**
 * @brief CRC-32 of a range.
 *
 * @param flash Flash.
 * @param addr Address.
 * @param len Number of bytes.
 * @param[out] crc CRC-32, set on success.
 * @return 0 or a negative errno.
 */
int pbl_flash_crc32(const struct pbl_flash *flash, uint32_t addr, size_t len, uint32_t *crc);

/**
 * @brief Legacy checksum of a range, as used by firmware images and resources.
 *
 * @param flash Flash.
 * @param addr Address.
 * @param len Number of bytes.
 * @param[out] crc Checksum, set on success.
 * @return 0 or a negative errno.
 */
int pbl_flash_crc32_legacy(const struct pbl_flash *flash, uint32_t addr, size_t len, uint32_t *crc);

/**
 * @name One-time programmable area
 *
 * The user OTP area of drivers that select @c FLASH_OTP: @c n_regions regions of
 * @c region_len bytes, region @c i starting at offset @c i * @c region_len. OTP bits are
 * programmed like the main array, from erased (1) to 0, and a locked region can no longer be
 * programmed or erased. Locking is irreversible: only the recovery firmware builds it, and it is
 * never done implicitly. The board names the ranges it stores data in as cells.
 * @{
 */

/**
 * @brief Get the OTP organization.
 *
 * @param flash Flash.
 * @param[out] info Organization.
 * @return 0, or @c -ENOTSUP without OTP.
 */
int pbl_flash_otp_get_info(const struct pbl_flash *flash, struct pbl_flash_otp_info *info);

/**
 * @brief Read from the OTP area.
 *
 * @param flash Flash.
 * @param offs Offset in the OTP area.
 * @param[out] buf Buffer.
 * @param len Number of bytes.
 * @return 0 or a negative errno.
 */
int pbl_flash_otp_read(const struct pbl_flash *flash, uint32_t offs, void *buf, size_t len);

/**
 * @brief Program the OTP area.
 *
 * @param flash Flash.
 * @param offs Offset in the OTP area.
 * @param buf Data.
 * @param len Number of bytes.
 * @return 0, @c -EROFS if a region in the range is locked, or another negative errno.
 */
int pbl_flash_otp_write(const struct pbl_flash *flash, uint32_t offs, const void *buf, size_t len);

/**
 * @brief Check whether an OTP region is locked.
 *
 * @param flash Flash.
 * @param region Region.
 * @param[out] locked Lock state.
 * @return 0 or a negative errno.
 */
int pbl_flash_otp_is_locked(const struct pbl_flash *flash, uint8_t region, bool *locked);

/**
 * @brief Lock an OTP region forever.
 *
 * @param flash Flash.
 * @param region Region.
 * @return 0, @c -ENOTSUP if the flash cannot lock it, or another negative errno.
 */
int pbl_flash_otp_lock(const struct pbl_flash *flash, uint8_t region);

/**
 * @brief Erase an OTP region.
 *
 * @param flash Flash.
 * @param region Region.
 * @return 0, @c -ENOTSUP if the flash cannot erase it, @c -EROFS if the region is locked,
 * or another negative errno.
 */
int pbl_flash_otp_erase(const struct pbl_flash *flash, uint8_t region);

/**
 * @brief Find an OTP cell by name.
 *
 * @param flash Flash.
 * @param name Name.
 * @return Cell, or NULL if the board has no such cell.
 */
const struct pbl_flash_otp_cell *pbl_flash_otp_cell_get(const struct pbl_flash *flash,
                                                        const char *name);

/**
 * @brief Get the size of an OTP cell.
 *
 * @param cell Cell.
 * @return Size of the cell, in bytes.
 */
size_t pbl_flash_otp_cell_get_size(const struct pbl_flash_otp_cell *cell);

/**
 * @brief Read an OTP cell.
 *
 * @param flash Flash.
 * @param cell Cell.
 * @param[out] buf Data.
 * @param len Size of @p buf in bytes, at least the size of the cell.
 * @return 0, @c -EINVAL if @p buf is too small, or another negative errno.
 */
int pbl_flash_otp_cell_read(const struct pbl_flash *flash, const struct pbl_flash_otp_cell *cell,
                            void *buf, size_t len);

/**
 * @brief Program the start of an OTP cell.
 *
 * @param flash Flash.
 * @param cell Cell.
 * @param buf Data.
 * @param len Number of bytes, at most the size of the cell.
 * @return 0, @c -EINVAL if @p len exceeds the cell, @c -EROFS if it is locked, or another
 * negative errno.
 */
int pbl_flash_otp_cell_write(const struct pbl_flash *flash, const struct pbl_flash_otp_cell *cell,
                             const void *buf, size_t len);

/**
 * @brief Check whether an OTP cell is locked, every region it spans being locked.
 *
 * @param flash Flash.
 * @param cell Cell.
 * @param[out] locked Lock state.
 * @return 0 or a negative errno.
 */
int pbl_flash_otp_cell_is_locked(const struct pbl_flash *flash,
                                 const struct pbl_flash_otp_cell *cell, bool *locked);

/** @} */

/** @} */
