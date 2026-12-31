/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/flash.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_flash_driver Flash drivers
 * @ingroup drivers_flash
 * @brief Interface for flash drivers.
 *
 * A driver embeds a struct pbl_flash in its instance, sets it up with PBL_FLASH_STATE_DEFINE()
 * and PBL_FLASH_INIT(), and implements the struct pbl_flash_ops the class calls.
 * @{
 */

/**
 * @brief Flash driver operations.
 *
 * Called with the device lock held, or without any OS service in coredump mode, which drivers
 * check with pbl_flash_in_coredump(): they must then poll instead of blocking.
 */
struct pbl_flash_ops {
  /**
   * Optional. Bring the hardware up. Also called by pbl_flash_coredump_init(), possibly after a
   * previous initialization. Returns 0 or a negative errno.
   */
  int (*init)(const struct pbl_flash *flash);
  /** Read @p len bytes. Returns 0 or a negative errno. */
  int (*read)(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len);
  /** Program @p len bytes, returning once they are programmed. Returns 0 or a negative errno. */
  int (*write)(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len);
  /**
   * Start erasing the sector or subsector of @p size bytes at @p addr. Returns 0, 1 if the erase
   * completed before returning, or a negative errno. Without @c erase_status, returns once the
   * erase is done.
   */
  int (*erase)(const struct pbl_flash *flash, uint32_t addr, uint32_t size);
  /**
   * Optional. Returns 0 once the erase is done, @c -EBUSY while it is in progress, @c -EAGAIN
   * while it is suspended, or another negative errno if it failed.
   */
  int (*erase_status)(const struct pbl_flash *flash);
  /**
   * Optional, with @c erase_status. Suspend the erase in progress. Returns 0, 1 if the erase had
   * already completed, or a negative errno.
   */
  int (*erase_suspend)(const struct pbl_flash *flash);
  /** With @c erase_suspend. Resume the suspended erase. Returns 0 or a negative errno. */
  int (*erase_resume)(const struct pbl_flash *flash);
  /** Optional. Power down while @p fn runs, with interrupts disabled. */
  void (*power_down)(const struct pbl_flash *flash, pbl_flash_pm_fn_t fn, void *arg);
  /**
   * Optional, not for a flash the CPU executes from. Power down until @c pm_resume, with
   * interrupts disabled. Returns 0, or @c -EBUSY while a transfer is in progress.
   */
  int (*pm_suspend)(const struct pbl_flash *flash);
  /** With @c pm_suspend. Power back up. */
  void (*pm_resume)(const struct pbl_flash *flash);
  /**
   * With @c pm_suspend. Get the time the part takes to power down and back up, in microseconds;
   * valid once initialized.
   */
  void (*pm_times)(const struct pbl_flash *flash, uint32_t *enter_us, uint32_t *exit_us);
  /** Optional. Return the hardware to the state the boot code expects, before a reset. */
  void (*stop)(const struct pbl_flash *flash);
  /** With OTP. Read @p len bytes at @p offs of OTP region @p region. */
  int (*otp_read)(const struct pbl_flash *flash, uint8_t region, uint32_t offs, void *buf,
                  size_t len);
  /** With OTP. Program @p len bytes at @p offs of OTP region @p region. */
  int (*otp_write)(const struct pbl_flash *flash, uint8_t region, uint32_t offs, const void *buf,
                   size_t len);
  /** With OTP. Check whether OTP region @p region is locked. */
  int (*otp_is_locked)(const struct pbl_flash *flash, uint8_t region, bool *locked);
  /** Optional. Lock OTP region @p region forever. */
  int (*otp_lock)(const struct pbl_flash *flash, uint8_t region);
  /** Optional. Erase OTP region @p region. */
  int (*otp_erase)(const struct pbl_flash *flash, uint8_t region);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_flash_state {
  const struct pbl_flash *flash;
  struct pbl_mutex lock;
  struct pbl_sem erase_sem;
  bool coredump;
  bool stopped;
  struct {
    bool enabled;
    uint32_t start;
    uint32_t end;
  } protect;
  struct {
    bool enabled;
    uint32_t start;
    uint32_t end;
  } locked;
  struct {
    atomic_bool in_progress;
    bool suspended;
    bool done;
    int error;
    uint8_t retries;
    uint32_t next;
    uint32_t end;
    uint32_t unit;
    uint32_t expected_ms;
    struct pbl_thread *thread;
    pbl_flash_erase_cb_t cb;
    void *arg;
  } erase;
  struct pbl_delayed_work poll_timer;
  struct pbl_delayed_work resume_timer;
  const uint8_t *map;
  uint32_t map_len;
};

extern const struct pbl_device_class pbl_flash_class;
int pbl_flash_dev_init(const struct pbl_device *dev);
/** @endcond */

/** @brief A flash. */
struct pbl_flash {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_flash_ops *ops;
  /** Runtime state. */
  struct pbl_flash_state *state;
  /** Geometry. */
  const struct pbl_flash_geometry *geometry;
  /** OTP organization, or NULL. */
  const struct pbl_flash_otp_info *otp;
  /** OTP cells, or NULL. */
  const struct pbl_flash_otp_layout *otp_layout;
};

/**
 * @brief Define the class state of flash @p sym, for the @c PBL_FLASH_*_DEFINE() macro of a
 * driver.
 *
 * @param sym Symbol of the flash instance.
 */
#define PBL_FLASH_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);     \
  static struct pbl_flash_state sym##_flash_state

/**
 * @brief Initializer for the struct pbl_flash of flash @p sym.
 *
 * @param sym Symbol of the flash instance, with its state defined by PBL_FLASH_STATE_DEFINE().
 * @param _name Name.
 * @param _parent Parent device, e.g. the memory controller, or NULL.
 * @param _ops Driver operations.
 * @param _geometry Geometry.
 * @param _otp OTP organization, or NULL.
 * @param _otp_layout OTP cells, or NULL.
 */
#define PBL_FLASH_INIT(sym, _name, _parent, _ops, _geometry, _otp, _otp_layout)              \
  {                                                                                          \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_flash_dev_init, _parent, &pbl_flash_class), \
    .ops = (_ops),                                                                           \
    .state = &sym##_flash_state,                                                             \
    .geometry = (_geometry),                                                                 \
    .otp = (_otp),                                                                           \
    .otp_layout = (_otp_layout),                                                             \
  }

/**
 * @brief Check whether the flash runs in coredump mode, for drivers.
 *
 * @param flash Flash.
 * @return True after pbl_flash_coredump_init().
 */
static inline bool pbl_flash_in_coredump(const struct pbl_flash *flash) {
  return flash->state->coredump;
}

/**
 * @brief Declare where the CPU reads the flash directly, for drivers.
 *
 * Reads inside the window then copy from memory instead of going through the driver. The driver
 * keeps the window coherent after it writes or erases.
 *
 * @param flash Flash.
 * @param ptr CPU address of the first byte, or NULL to remove the window.
 * @param len Size of the window in bytes.
 */
void pbl_flash_set_map(const struct pbl_flash *flash, const void *ptr, uint32_t len);

/** @} */
