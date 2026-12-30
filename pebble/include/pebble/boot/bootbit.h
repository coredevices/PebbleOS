/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>

/**
 * @defgroup boot_bootbit Boot bits
 * @brief Flags shared with the bootloader across resets.
 *
 * The bootloader reads and writes the same bits, so their positions never change.
 *
 * @code{.c}
 * (void)bootbit_set(BOOTBIT_FORCE_PRF);
 * pbl_reboot();
 * @endcode
 * @{
 */

/** @brief Boot bits, by position. */
enum bootbit {
  /** The boot bits hold valid values. */
  BOOTBIT_INITIALIZED = 0,
  /** A new firmware is ready for the bootloader to install. */
  BOOTBIT_NEW_FW_AVAILABLE = 1,
  /** The bootloader is installing a new firmware. */
  BOOTBIT_NEW_FW_UPDATE_IN_PROGRESS = 2,
  /** Firmware start failure count, bit 0. */
  BOOTBIT_FW_START_FAIL_STRIKE_ONE = 3,
  /** Firmware start failure count, bit 1. */
  BOOTBIT_FW_START_FAIL_STRIKE_TWO = 4,
  /** Recovery firmware start failure count, bit 0. */
  BOOTBIT_RECOVERY_LOAD_FAIL_STRIKE_ONE = 5,
  /** Recovery firmware start failure count, bit 1. */
  BOOTBIT_RECOVERY_LOAD_FAIL_STRIKE_TWO = 6,
  /** The bootloader is starting the recovery firmware. */
  BOOTBIT_RECOVERY_START_IN_PROGRESS = 7,
  /** The firmware failed and reset. */
  BOOTBIT_SOFTWARE_FAILURE_OCCURRED = 9,
  /** Reset loop count, bit 0. */
  BOOTBIT_RESET_LOOP_DETECT_ONE = 11,
  /** Reset loop count, bit 1. */
  BOOTBIT_RESET_LOOP_DETECT_TWO = 12,
  /** Reset loop count, bit 2. */
  BOOTBIT_RESET_LOOP_DETECT_THREE = 13,
  /** The firmware has run long enough to be considered stable. */
  BOOTBIT_FW_STABLE = 14,
  /** The bootloader installed a new firmware. */
  BOOTBIT_NEW_FW_INSTALLED = 15,
  /** Start the recovery firmware on the next boot. */
  BOOTBIT_FORCE_PRF = 17,
  /** A new recovery firmware is ready, for the firmware to install on the next boot. */
  BOOTBIT_NEW_PRF_AVAILABLE = 18,
  /** Enter the bootloader's USB DFU mode on the next boot. */
  BOOTBIT_FORCE_DFU = 20,
  /** Count of failed copies of the new recovery firmware, bit 0. */
  BOOTBIT_PRF_UPDATE_FAIL_STRIKE_ONE = 21,
  /** Count of failed copies of the new recovery firmware, bit 1. */
  BOOTBIT_PRF_UPDATE_FAIL_STRIKE_TWO = 22,
};

/**
 * @brief Set a boot bit.
 *
 * @param bit Boot bit.
 * @return 0 on success or a negative errno from the retained memory.
 */
int bootbit_set(enum bootbit bit);

/**
 * @brief Clear a boot bit.
 *
 * @param bit Boot bit.
 * @return 0 on success or a negative errno from the retained memory.
 */
int bootbit_clear(enum bootbit bit);

/**
 * @brief Test a boot bit.
 *
 * @param bit Boot bit.
 * @return true if the bit is set, false if it is clear or the retained memory cannot be read.
 */
bool bootbit_test(enum bootbit bit);

/** Highest count of firmware start failures. */
#define BOOTBIT_FW_FAIL_COUNT_MAX 3U
/** Highest count of recovery firmware start failures. */
#define BOOTBIT_RECOVERY_FAIL_COUNT_MAX 3U
/** Highest count of the reset loop detection. */
#define BOOTBIT_RESET_LOOP_COUNT_MAX 7U
/** Highest count of failed copies of the new recovery firmware. */
#define BOOTBIT_PRF_UPDATE_FAIL_COUNT_MAX 3U

/**
 * @brief Test a boot bit and clear it if set.
 *
 * @param bit Boot bit.
 * @return true if the bit was set.
 */
static inline bool bootbit_test_and_clear(enum bootbit bit) {
  if (!bootbit_test(bit)) {
    return false;
  }

  (void)bootbit_clear(bit);

  return true;
}

static inline unsigned int bootbit__count_get(enum bootbit first, unsigned int width) {
  unsigned int count = 0U;

  for (unsigned int i = 0U; i < width; i++) {
    if (bootbit_test((enum bootbit)(first + i))) {
      count |= PBL_BIT(i);
    }
  }

  return count;
}

static inline int bootbit__count_set(enum bootbit first, unsigned int width, unsigned int count) {
  for (unsigned int i = 0U; i < width; i++) {
    enum bootbit bit = (enum bootbit)(first + i);
    int ret;

    ret = ((count & PBL_BIT(i)) != 0U) ? bootbit_set(bit) : bootbit_clear(bit);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

/**
 * @brief Get the count of firmware start failures.
 *
 * @return Count, up to @ref BOOTBIT_FW_FAIL_COUNT_MAX.
 */
static inline unsigned int bootbit_fw_fail_count_get(void) {
  return bootbit__count_get(BOOTBIT_FW_START_FAIL_STRIKE_ONE, 2U);
}

/**
 * @brief Set the count of firmware start failures.
 *
 * @param count Count, up to @ref BOOTBIT_FW_FAIL_COUNT_MAX.
 * @return 0 on success or a negative errno from the retained memory.
 */
static inline int bootbit_fw_fail_count_set(unsigned int count) {
  return bootbit__count_set(BOOTBIT_FW_START_FAIL_STRIKE_ONE, 2U, count);
}

/**
 * @brief Get the count of recovery firmware start failures.
 *
 * @return Count, up to @ref BOOTBIT_RECOVERY_FAIL_COUNT_MAX.
 */
static inline unsigned int bootbit_recovery_fail_count_get(void) {
  return bootbit__count_get(BOOTBIT_RECOVERY_LOAD_FAIL_STRIKE_ONE, 2U);
}

/**
 * @brief Set the count of recovery firmware start failures.
 *
 * @param count Count, up to @ref BOOTBIT_RECOVERY_FAIL_COUNT_MAX.
 * @return 0 on success or a negative errno from the retained memory.
 */
static inline int bootbit_recovery_fail_count_set(unsigned int count) {
  return bootbit__count_set(BOOTBIT_RECOVERY_LOAD_FAIL_STRIKE_ONE, 2U, count);
}

/**
 * @brief Get the count of the reset loop detection.
 *
 * @return Count, up to @ref BOOTBIT_RESET_LOOP_COUNT_MAX.
 */
static inline unsigned int bootbit_reset_loop_count_get(void) {
  return bootbit__count_get(BOOTBIT_RESET_LOOP_DETECT_ONE, 3U);
}

/**
 * @brief Set the count of the reset loop detection.
 *
 * @param count Count, up to @ref BOOTBIT_RESET_LOOP_COUNT_MAX.
 * @return 0 on success or a negative errno from the retained memory.
 */
static inline int bootbit_reset_loop_count_set(unsigned int count) {
  return bootbit__count_set(BOOTBIT_RESET_LOOP_DETECT_ONE, 3U, count);
}

/**
 * @brief Get the count of failed copies of the new recovery firmware.
 *
 * @return Count, up to @ref BOOTBIT_PRF_UPDATE_FAIL_COUNT_MAX.
 */
static inline unsigned int bootbit_prf_update_fail_count_get(void) {
  return bootbit__count_get(BOOTBIT_PRF_UPDATE_FAIL_STRIKE_ONE, 2U);
}

/**
 * @brief Set the count of failed copies of the new recovery firmware.
 *
 * @param count Count, up to @ref BOOTBIT_PRF_UPDATE_FAIL_COUNT_MAX.
 * @return 0 on success or a negative errno from the retained memory.
 */
static inline int bootbit_prf_update_fail_count_set(unsigned int count) {
  return bootbit__count_set(BOOTBIT_PRF_UPDATE_FAIL_STRIKE_ONE, 2U, count);
}

/** @} */
