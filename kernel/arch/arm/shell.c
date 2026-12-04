/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stddef.h>

#include <pbl/kernel/compiler.h>
#include <pbl/shell/shell.h>

// Known register values at a known instruction, for tests to look for in the core dump.
static void PBL_NAKED prv_fault(void) {
  __asm volatile(
      "ldr r0, =0x10101010\n"
      "ldr r1, =0x11111111\n"
      "ldr r2, =0x12121212\n"
      "ldr r3, =0x13131313\n"
      "ldr r4, =0x14141414\n"
      "ldr r5, =0x15151515\n"
      "ldr r6, =0x16161616\n"
      "ldr r7, =0x17171717\n"
      "ldr r8, =0x18181818\n"
      "ldr r9, =0x19191919\n"
      "ldr r10, =0x1a1a1a1a\n"
      "ldr r11, =0x1b1b1b1b\n"
      "ldr r12, =0x1c1c1c1c\n"
      "udf #0\n"
      ".ltorg\n");
}

static int prv_cmd_fault(const struct pbl_shell *sh, size_t argc, char **argv) {
  prv_fault();
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_kernel, fault, nullptr, "Trigger a fault with known registers",
                     prv_cmd_fault, 0, 0);
