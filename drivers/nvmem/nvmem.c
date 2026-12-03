/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/nvmem/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_nvmem_class, "nvmem");

static int prv_check(const struct pbl_nvmem *nvmem, unsigned int offset, size_t bytes) {
  if (!pbl_device_is_ready(&nvmem->dev)) {
    return -ENODEV;
  }

  if (bytes == 0U || offset >= nvmem->size || bytes > nvmem->size - offset ||
      offset % nvmem->stride != 0U || bytes % nvmem->word_size != 0U) {
    return -EINVAL;
  }

  return 0;
}

int pbl_nvmem_device_read(const struct pbl_nvmem *nvmem, unsigned int offset, size_t bytes,
                          void *buf) {
  int ret;

  ret = prv_check(nvmem, offset, bytes);
  if (ret != 0) {
    return ret;
  }

  return nvmem->ops->reg_read(nvmem, offset, buf, bytes);
}

int pbl_nvmem_device_write(const struct pbl_nvmem *nvmem, unsigned int offset, size_t bytes,
                           const void *buf) {
  int ret;

  ret = prv_check(nvmem, offset, bytes);
  if (ret != 0) {
    return ret;
  }

  if (nvmem->ops->reg_write == nullptr) {
    return -EPERM;
  }

  return nvmem->ops->reg_write(nvmem, offset, buf, bytes);
}

int pbl_nvmem_cell_init(const struct pbl_nvmem_cell *cell) {
  return pbl_device_init(&cell->nvmem->dev) == 0 ? 0 : -ENODEV;
}

int pbl_nvmem_cell_read(const struct pbl_nvmem_cell *cell, void *buf, size_t len) {
  if (len < cell->bytes) {
    return -EINVAL;
  }

  return pbl_nvmem_device_read(cell->nvmem, cell->offset, cell->bytes, buf);
}

int pbl_nvmem_cell_write(const struct pbl_nvmem_cell *cell, const void *buf, size_t len) {
  if (len != cell->bytes) {
    return -EINVAL;
  }

  return pbl_nvmem_device_write(cell->nvmem, cell->offset, cell->bytes, buf);
}

size_t pbl_nvmem_cell_get_size(const struct pbl_nvmem_cell *cell) {
  return cell->bytes;
}
