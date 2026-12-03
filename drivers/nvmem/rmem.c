/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <pbl/crc/crc.h>
#include <pbl/devicetree.h>
#include <pbl/drivers/nvmem/rmem.h>
#include <pbl/util/misc.h>

static inline const struct pbl_nvmem_rmem *prv_rmem(const struct pbl_nvmem *nvmem) {
  return PBL_CONTAINER_OF(nvmem, const struct pbl_nvmem_rmem, nvmem);
}

static uint32_t *prv_crc(const struct pbl_nvmem_rmem *rmem) {
  return (uint32_t *)(rmem->base + rmem->nvmem.size);
}

int pbl_nvmem_rmem_init(const struct pbl_device *dev) {
  const struct pbl_nvmem_rmem *rmem = prv_rmem(PBL_CONTAINER_OF(dev, const struct pbl_nvmem, dev));

  if (rmem->crc && pbl_crc32(0U, (const void *)rmem->base, rmem->nvmem.size) != *prv_crc(rmem)) {
    memset((void *)rmem->base, 0, rmem->nvmem.size);
    *prv_crc(rmem) = pbl_crc32(0U, (const void *)rmem->base, rmem->nvmem.size);
  }

  return 0;
}

static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  memcpy(val, (const void *)(prv_rmem(nvmem)->base + offset), bytes);

  return 0;
}

static int prv_reg_write(const struct pbl_nvmem *nvmem, unsigned int offset, const void *val,
                         size_t bytes) {
  const struct pbl_nvmem_rmem *rmem = prv_rmem(nvmem);

  memcpy((void *)(rmem->base + offset), val, bytes);
  if (rmem->crc) {
    *prv_crc(rmem) = pbl_crc32(0U, (const void *)rmem->base, nvmem->size);
  }

  return 0;
}

const struct pbl_nvmem_ops pbl_nvmem_rmem_ops = {
  .reg_read = prv_reg_read,
  .reg_write = prv_reg_write,
};

#include PBL_DT_INSTANCES(rmem)
