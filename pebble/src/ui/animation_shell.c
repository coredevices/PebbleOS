/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SHELL

#include <inttypes.h>

#include <pbl/kernel/time.h>
#include <pbl/shell/shell.h>

#include <pebble/core/system_applib_state.h>
#include <pebble/graphics/animation/private.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/syscall/syscall.h>

static int prv_cmd_anim_info(const struct pbl_shell *sh, size_t argc, char **argv) {
  const uint32_t now_ms = (sys_get_ticks() * 1000 + PBL_TICK_HZ / 2) / PBL_TICK_HZ;
  pbl_shell_print(sh, "Now: %" PRIu32, now_ms);

  pbl_shell_print(sh, "Kernel Animations:");
  animation_private_dump(sh, system_applib_get_animation_state());

  pbl_shell_print(sh, "App Animations:");
  animation_private_dump(sh, app_state_get_animation_state());
  return 0;
}

static int prv_cmd_anim_pause(const struct pbl_shell *sh, size_t argc, char **argv) {
  animation_private_pause();
  return 0;
}

static int prv_cmd_anim_resume(const struct pbl_shell *sh, size_t argc, char **argv) {
  animation_private_resume();
  return 0;
}

static const struct pbl_shell_cmd sub_ui_anim[] = {
  PBL_SHELL_CMD(info, nullptr, "Dump the scheduled animations", prv_cmd_anim_info),
  PBL_SHELL_CMD(pause, nullptr, "Pause all animations", prv_cmd_anim_pause),
  PBL_SHELL_CMD(resume, nullptr, "Resume all animations", prv_cmd_anim_resume),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_SUBCMD_ADD(sub_ui, anim, sub_ui_anim, "Animations", nullptr, 0, 0);

#endif
