/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <pbl/drivers/nvmem/posix.h>

#include <posix_host.h>

static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  memcpy(val, (const uint8_t *)posix_host_retained() + offset, bytes);

  return 0;
}

static int prv_reg_write(const struct pbl_nvmem *nvmem, unsigned int offset, const void *val,
                         size_t bytes) {
  memcpy((uint8_t *)posix_host_retained() + offset, val, bytes);

  return 0;
}

static const struct pbl_nvmem_ops s_ops = {
  .reg_read = prv_reg_read,
  .reg_write = prv_reg_write,
};

PBL_DEVICE_STATE_DEFINE(pbl_nvmem_posix);
const struct pbl_nvmem pbl_nvmem_posix = PBL_NVMEM_INIT(
    pbl_nvmem_posix, "retained", nullptr, nullptr, &s_ops,
    POSIX_HOST_RETAINED_WORDS * sizeof(uint32_t), sizeof(uint32_t), sizeof(uint32_t));
PBL_DEVICE_REGISTER(pbl_nvmem_posix, &pbl_nvmem_posix.dev);
PBL_DEVICE_EARLY(pbl_nvmem_posix, &pbl_nvmem_posix.dev);
