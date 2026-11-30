/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SHELL

#include <errno.h>
#include <string.h>

#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>
#include <pbl/shell/shell.h>
#include <pbl/util/size.h>

#include <pebble/services/runlevel.h>

PBL_SHELL_SUBCMD_SET_CREATE(sub_pebble);
PBL_SHELL_CMD_REGISTER(pebble, sub_pebble, "Firmware", nullptr);

PBL_SHELL_SUBCMD_SET_CREATE(sub_sys);
PBL_SHELL_SUBCMD_ADD(sub_pebble, sys, sub_sys, "System control", nullptr, 0, 0);

static const char *s_runlevel_names[] = {
#define RUNLEVEL(number, name) [number] = #name,
#include <pebble/services/runlevel.def>
#undef RUNLEVEL
};

static void prv_list_runlevels(const struct pbl_shell *sh) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_runlevel_names); ++i) {
    pbl_shell_print(sh, "%u - %s", (unsigned int)i, s_runlevel_names[i]);
  }
}

static int prv_cmd_runlevel(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (strcmp(argv[1], "list") == 0) {
    prv_list_runlevels(sh);
    return 0;
  }

  long runlevel;
  if (pbl_shell_strtol(argv[1], &runlevel) != 0 || runlevel < 0 || runlevel >= RunLevel_COUNT) {
    pbl_shell_error(sh, "invalid runlevel '%s', choices:", argv[1]);
    prv_list_runlevels(sh);
    return -EINVAL;
  }

  pbl_shell_print(sh, "Switching to runlevel %s", s_runlevel_names[runlevel]);
  services_set_runlevel((RunLevel)runlevel);
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_sys, runlevel, nullptr, "Set the runlevel <n|list>", prv_cmd_runlevel, 2,
                     0);

#ifdef CONFIG_MALLOC_INSTRUMENTATION
static void prv_heap_dump_line(const char *line, void *arg) {
  pbl_shell_print(arg, "%s", line);
}

static int prv_cmd_heap_kernel(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_heap_dump(pbl_malloc_heap(), prv_heap_dump_line, (void *)sh);
  return 0;
}

PBL_SHELL_SUBCMD_SET_CREATE(sub_sys_heap);
PBL_SHELL_SUBCMD_ADD(sub_sys, heap, sub_sys_heap, "Dump heap allocations", nullptr, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_sys_heap, kernel, nullptr, "Dump the kernel heap", prv_cmd_heap_kernel, 0,
                     0);
#endif

#endif
