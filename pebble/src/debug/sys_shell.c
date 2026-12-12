/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SHELL

#include <errno.h>
#include <string.h>

#include <pbl/kernel/delay.h>
#include <pbl/kernel/reboot.h>
#include <pbl/shell/shell.h>

#include <pebble/boot/bootbit.h>
#include <pebble/core/event_loop.h>
#include <pebble/process_management/worker_manager.h>
#include <pebble/system/factory_reset.h>
#include <pebble/system/reboot_reason.h>

#ifdef CONFIG_BOOTLOADER_DFU
static int prv_cmd_dfu(const struct pbl_shell *sh, size_t argc, char **argv) {
  RebootReason reason = {RebootReasonCode_Serial, 0};
  reboot_reason_set(&reason);
  (void)bootbit_set(BOOTBIT_FORCE_DFU);
  pbl_reboot();
}
#endif

static int prv_cmd_crash(const struct pbl_shell *sh, size_t argc, char **argv) {
  RebootReason reason = {RebootReasonCode_LauncherPanic, 0};
  reboot_reason_set(&reason);
  pbl_reboot();
}

static int prv_cmd_crash_hard(const struct pbl_shell *sh, size_t argc, char **argv) {
  RebootReason reason = {RebootReasonCode_HardFault, 0};
  reboot_reason_set(&reason);
  (void)bootbit_fw_fail_count_set(2U);
  (void)bootbit_set(BOOTBIT_SOFTWARE_FAILURE_OCCURRED);
  (void)bootbit_clear(BOOTBIT_FW_STABLE);
  pbl_reboot_emergency();
}

static int prv_cmd_factory_reset(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (argc < 2) {
    factory_reset(false /* should_shutdown */);
    return 0;
  }

#ifdef CONFIG_FS
  if (strcmp(argv[1], "fast") == 0) {
    worker_manager_disable();

    while (worker_manager_get_current_worker_md()) {
      pbl_sleep_ms(3);
    }

    launcher_task_add_callback(factory_reset_fast, nullptr);
    return 0;
  }
#endif

  pbl_shell_error(sh, "unknown mode '%s'", argv[1]);
  return -EINVAL;
}

static int prv_cmd_bootbit(const struct pbl_shell *sh, size_t argc, char **argv) {
  unsigned long bit;
  unsigned long value;
  int ret;

  if (pbl_shell_strtoul(argv[1], &bit) != 0 || bit > 31) {
    pbl_shell_error(sh, "invalid bit number '%s'", argv[1]);
    return -EINVAL;
  }

  if (pbl_shell_strtoul(argv[2], &value) != 0 || value > 1) {
    pbl_shell_error(sh, "invalid bit value '%s', pick 1 or 0", argv[2]);
    return -EINVAL;
  }

  if (value == 0) {
    ret = bootbit_clear((enum bootbit)bit);
  } else {
    ret = bootbit_set((enum bootbit)bit);
  }

  if (ret != 0) {
    pbl_shell_error(sh, "boot bit update failed (%d)", ret);
  }

  return ret;
}

#ifdef CONFIG_BOOTLOADER_DFU
PBL_SHELL_SUBCMD_ADD(sub_sys, dfu, nullptr, "Reset into the bootloader USB DFU mode", prv_cmd_dfu,
                     0, 0);
#endif
PBL_SHELL_SUBCMD_ADD(sub_sys, crash, nullptr, "Reset as if the launcher panicked", prv_cmd_crash, 0,
                     0);
PBL_SHELL_SUBCMD_ADD(sub_sys, crash_hard, nullptr, "Hard reset as if the firmware failed to start",
                     prv_cmd_crash_hard, 0, 0);
#ifdef CONFIG_FS
PBL_SHELL_SUBCMD_ADD(sub_sys, factory_reset, nullptr, "Factory reset [fast]", prv_cmd_factory_reset,
                     1, 1);
#else
PBL_SHELL_SUBCMD_ADD(sub_sys, factory_reset, nullptr, "Factory reset", prv_cmd_factory_reset, 1, 0);
#endif
PBL_SHELL_SUBCMD_ADD(sub_sys, bootbit, nullptr, "Set a boot bit <bit> <0|1>", prv_cmd_bootbit, 3,
                     0);

#endif
