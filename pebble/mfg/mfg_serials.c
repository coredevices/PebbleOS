/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "mfg_serials.h"

#include <string.h>

#include <pbl/drivers/flash.h>

// Cells of the user OTP area of the flash, named by the board's tree
#define CELL_HW_VERSION  "hw-version"
#define CELL_SERIAL      "serial-number"
#define CELL_PCBA_SERIAL "pcba-serial-number"
#define CELL_LEN         32U
#define FLASH_ERASE_VAL  0xFFU

static const char DUMMY_SERIAL[MFG_SERIAL_NUMBER_SIZE + 1] = "XXXXXXXXXXXX";
// FIXME: shouldn't the dummy HWVER be 9 X's?
static const char DUMMY_HWVER[MFG_HW_VERSION_SIZE + 1] = "XXXXXXXX";
static const char DUMMY_PCBA_SERIAL[MFG_PCBA_SERIAL_NUMBER_SIZE + 1] = "XXXXXXXXXXXX";

static char s_serial[CELL_LEN];
static char s_hw_version[CELL_LEN];
static char s_pcba_serial[CELL_LEN];

#if defined(CONFIG_FLASH_OTP)
static const struct pbl_flash_otp_cell *prv_cell(const char *name) {
  const struct pbl_flash_otp_cell *cell = pbl_flash_otp_cell_get(FLASH, name);

  if (cell == nullptr || cell->len != CELL_LEN) {
    return nullptr;
  }

  return cell;
}

// A cell holds a value once written with its terminator: an erased one has none
static bool prv_read(const struct pbl_flash_otp_cell *cell, char *buf) {
  return pbl_flash_otp_read(FLASH, cell->offset, buf, CELL_LEN) == 0 &&
         memchr(buf, '\0', CELL_LEN) != nullptr;
}

// The lock covers a whole region, including cells never written
static bool prv_is_locked(const struct pbl_flash_otp_cell *cell) {
  struct pbl_flash_otp_info info;
  bool locked;

  if (pbl_flash_otp_get_info(FLASH, &info) != 0 ||
      pbl_flash_otp_is_locked(FLASH, (uint8_t)(cell->offset / info.region_len), &locked) != 0) {
    return false;
  }

  return locked;
}
#endif

static const char *prv_get(const char *name, char *buf, const char *dummy) {
#if defined(CONFIG_FLASH_OTP)
  const struct pbl_flash_otp_cell *cell = prv_cell(name);

  if (cell != nullptr && prv_read(cell, buf) && prv_is_locked(cell)) {
    return buf;
  }
#endif

  return dummy;
}

static MfgSerialsResult prv_write(const char *name, const char *value) {
#if defined(CONFIG_FLASH_OTP)
  const struct pbl_flash_otp_cell *cell = prv_cell(name);
  char buf[CELL_LEN];
  size_t len = strlen(value);

  if (cell == nullptr || len >= CELL_LEN ||
      pbl_flash_otp_read(FLASH, cell->offset, buf, CELL_LEN) != 0) {
    return MfgSerialsResultFailNoMoreSpace;
  }

  for (size_t i = 0U; i < CELL_LEN; i++) {
    if ((uint8_t)buf[i] != FLASH_ERASE_VAL) {
      return MfgSerialsResultFailNoMoreSpace;
    }
  }

  if (pbl_flash_otp_write(FLASH, cell->offset, value, len + 1U) != 0 || !prv_read(cell, buf) ||
      memcmp(buf, value, len + 1U) != 0) {
    return MfgSerialsResultFailNoMoreSpace;
  }

  return MfgSerialsResultSuccess;
#else
  return MfgSerialsResultFailNoMoreSpace;
#endif
}

const char *mfg_get_serial_number(void) {
  return prv_get(CELL_SERIAL, s_serial, DUMMY_SERIAL);
}

const char *mfg_get_hw_version(void) {
  return prv_get(CELL_HW_VERSION, s_hw_version, DUMMY_HWVER);
}

const char *mfg_get_pcba_serial_number(void) {
  return prv_get(CELL_PCBA_SERIAL, s_pcba_serial, DUMMY_PCBA_SERIAL);
}

MfgSerialsResult mfg_write_serial_number(const char *serial, size_t serial_size) {
  if ((serial_size != (MFG_SERIAL_NUMBER_SIZE)) || (serial[serial_size] != '\0')) {
    return MfgSerialsResultFailIncorrectLength;
  }

  return prv_write(CELL_SERIAL, serial);
}

MfgSerialsResult mfg_write_pcba_serial_number(const char *serial, size_t serial_size) {
  if ((serial_size > MFG_PCBA_SERIAL_NUMBER_SIZE) || (serial[serial_size] != '\0')) {
    return MfgSerialsResultFailIncorrectLength;
  }

  return prv_write(CELL_PCBA_SERIAL, serial);
}

MfgSerialsResult mfg_write_hw_version(const char *hwver, size_t hwver_size) {
  if ((hwver_size > MFG_HW_VERSION_SIZE) || hwver[hwver_size] != '\0') {
    return MfgSerialsResultFailIncorrectLength;
  }

  return prv_write(CELL_HW_VERSION, hwver);
}

#if defined(CONFIG_SHELL) && defined(CONFIG_RECOVERY_FW)
#include <errno.h>

#include <pbl/shell/shell.h>

static int prv_print_feedback(const struct pbl_shell *sh, const MfgSerialsResult result) {
  switch (result) {
    case MfgSerialsResultFailIncorrectLength:
      pbl_shell_error(sh, "Incorrect length");
      return -EINVAL;
    case MfgSerialsResultFailNoMoreSpace:
      pbl_shell_error(sh, "No more space!");
      return -ENOSPC;
    case MfgSerialsResultSuccess:
      pbl_shell_print(sh, "OK");
      return 0;
    default:
      return -EIO;
  }
}

static int prv_cmd_serial(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (argc == 1) {
    pbl_shell_print(sh, "%s", mfg_get_serial_number());
    return 0;
  }

  MfgSerialsResult result;
  size_t len = strlen(argv[1]);
  if ((len >= 11) && (len <= MFG_SERIAL_NUMBER_SIZE)) {
    result = mfg_write_serial_number(argv[1], len);
  } else {
    result = MfgSerialsResultFailIncorrectLength;
  }

  return prv_print_feedback(sh, result);
}

static int prv_cmd_hwver(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (argc == 1) {
    pbl_shell_print(sh, "%s", mfg_get_hw_version());
    return 0;
  }

  MfgSerialsResult result;
  size_t len = strlen(argv[1]);
  if (len > 0) {
    result = mfg_write_hw_version(argv[1], len);
  } else {
    result = MfgSerialsResultFailIncorrectLength;
  }

  return prv_print_feedback(sh, result);
}

static int prv_cmd_pcbaserial(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (argc == 1) {
    pbl_shell_print(sh, "%s", mfg_get_pcba_serial_number());
    return 0;
  }

  MfgSerialsResult result;
  size_t len = strlen(argv[1]);
  if ((len > 0) && (len <= MFG_PCBA_SERIAL_NUMBER_SIZE)) {
    result = mfg_write_pcba_serial_number(argv[1], len);
  } else {
    result = MfgSerialsResultFailIncorrectLength;
  }

  return prv_print_feedback(sh, result);
}

PBL_SHELL_SUBCMD_ADD(sub_mfg, serial, nullptr, "Read or write the serial number [serial]",
                     prv_cmd_serial, 1, 1);
PBL_SHELL_SUBCMD_ADD(sub_mfg, hwver, nullptr, "Read or write the HW version [hwver]", prv_cmd_hwver,
                     1, 1);
PBL_SHELL_SUBCMD_ADD(sub_mfg, pcbaserial, nullptr, "Read or write the PCBA serial number [serial]",
                     prv_cmd_pcbaserial, 1, 1);
#endif
