/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbl/drivers/reboot_mode/driver.h>
#include <pbl/kernel/reboot.h>
#include <pbl/util/misc.h>
#include <pbl/util/string.h>

// Longest command matched once its separators become dashes
#define CMD_MAX_LEN 32U

PBL_DEVICE_CLASS_DEFINE(pbl_reboot_mode_class, "reboot_mode");

static uint32_t prv_find(const struct pbl_reboot_mode *rm, const char *name) {
  for (size_t i = 0U; i < rm->num_modes; i++) {
    if (strcmp(rm->modes[i].name, name) == 0) {
      return rm->modes[i].magic;
    }
  }

  return 0U;
}

static uint32_t prv_magic(const struct pbl_reboot_mode *rm, const char *cmd) {
  char normalized[CMD_MAX_LEN + 1U];
  uint32_t magic;
  size_t len;

  if (cmd == nullptr) {
    cmd = "normal";
  }

  magic = prv_find(rm, cmd);
  if (magic != 0U) {
    return magic;
  }

  len = strnlen(cmd, CMD_MAX_LEN + 1U);
  if (len > CMD_MAX_LEN) {
    return 0U;
  }

  for (size_t i = 0U; i <= len; i++) {
    char c = cmd[i];

    normalized[i] = ((c == ' ') || (c == ',') || (c == '/')) ? '-' : c;
  }

  return prv_find(rm, normalized);
}

int pbl_reboot_mode_dev_init(const struct pbl_device *dev) {
  const struct pbl_reboot_mode *rm = PBL_CONTAINER_OF(dev, const struct pbl_reboot_mode, dev);
  int ret;

  ret = rm->ops->read(rm, rm->last);
  if (ret != 0) {
    return ret;
  }

  if (*rm->last == 0U) {
    return 0;
  }

  return rm->ops->write(rm, 0U);
}

void pbl_reboot_mode_restart(enum pbl_sys_off_mode mode, void *user_data) {
  const struct pbl_reboot_mode *rm = user_data;
  uint32_t magic;

  if (!pbl_device_is_ready(&rm->dev)) {
    return;
  }

  magic = prv_magic(rm, pbl_sys_off_get_cmd());
  if (magic == 0U) {
    return;
  }

  (void)rm->ops->write(rm, magic);
}

int pbl_reboot_mode_get(const struct pbl_reboot_mode *rm, const char **mode) {
  if (!pbl_device_is_ready(&rm->dev)) {
    return -ENODEV;
  }

  *mode = nullptr;
  for (size_t i = 0U; i < rm->num_modes; i++) {
    if ((*rm->last != 0U) && (rm->modes[i].magic == *rm->last)) {
      *mode = rm->modes[i].name;
      break;
    }
  }

  return 0;
}
