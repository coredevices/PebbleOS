/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/firmware/firmware.h>

int pbl_firmware_request(const char *name, struct pbl_firmware *fw) {
  for (size_t i = 0U; i < pbl_firmware_num_builtins; i++) {
    const struct pbl_firmware_builtin *builtin = &pbl_firmware_builtins[i];

    if (strcmp(builtin->name, name) == 0) {
      fw->data = builtin->data;
      fw->size = builtin->size;
      return 0;
    }
  }

  return -ENOENT;
}

void pbl_firmware_release(struct pbl_firmware *fw) {
  fw->data = nullptr;
  fw->size = 0U;
}
