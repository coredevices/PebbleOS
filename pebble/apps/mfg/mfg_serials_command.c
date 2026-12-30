/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SHELL
#include <errno.h>
#include <string.h>

#include <pbl/shell/shell.h>

#include <pebble/services/mfg_serials.h>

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
