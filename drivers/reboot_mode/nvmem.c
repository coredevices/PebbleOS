/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/nvmem.h>
#include <pbl/drivers/reboot_mode/driver.h>
#include <pbl/drivers/reboot_mode/nvmem.h>
#include <pbl/util/misc.h>

static const struct pbl_nvmem_cell *prv_cell(const struct pbl_reboot_mode *rm) {
  return &PBL_CONTAINER_OF(rm, const struct pbl_reboot_mode_nvmem, rm)->cell;
}

static int prv_read(const struct pbl_reboot_mode *rm, uint32_t *magic) {
  const struct pbl_nvmem_cell *cell = prv_cell(rm);
  size_t bytes = pbl_nvmem_cell_get_size(cell);
  uint8_t buf[sizeof(uint32_t)];
  int ret;

  if (bytes > sizeof(buf)) {
    return -EINVAL;
  }

  ret = pbl_nvmem_cell_read(cell, buf, sizeof(buf));
  if (ret != 0) {
    return ret;
  }

  *magic = 0U;
  for (size_t i = 0U; i < bytes; i++) {
    *magic |= (uint32_t)buf[i] << (8U * i);
  }

  return 0;
}

static int prv_write(const struct pbl_reboot_mode *rm, uint32_t magic) {
  const struct pbl_nvmem_cell *cell = prv_cell(rm);
  size_t bytes = pbl_nvmem_cell_get_size(cell);
  uint8_t buf[sizeof(uint32_t)];

  if (bytes > sizeof(buf)) {
    return -EINVAL;
  }

  for (size_t i = 0U; i < bytes; i++) {
    buf[i] = (uint8_t)(magic >> (8U * i));
  }

  return pbl_nvmem_cell_write(cell, buf, bytes);
}

const struct pbl_reboot_mode_ops pbl_reboot_mode_nvmem_ops = {
  .read = prv_read,
  .write = prv_write,
};

#include PBL_DT_INSTANCES(nvmem_reboot_mode)
