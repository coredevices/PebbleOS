/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/nvmem/rtc_backup.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

static inline uintptr_t prv_base(const struct pbl_nvmem *nvmem) {
  return PBL_CONTAINER_OF(nvmem, const struct pbl_nvmem_rtc_backup, nvmem)->base;
}

static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  uint8_t *out = val;

  for (size_t i = 0U; i < bytes; i += sizeof(uint32_t)) {
    const uint32_t word = pbl_readl(prv_base(nvmem) + offset + i);

    memcpy(&out[i], &word, sizeof(word));
  }

  return 0;
}

static int prv_reg_write(const struct pbl_nvmem *nvmem, unsigned int offset, const void *val,
                         size_t bytes) {
  const uint8_t *in = val;

  for (size_t i = 0U; i < bytes; i += sizeof(uint32_t)) {
    uint32_t word;

    memcpy(&word, &in[i], sizeof(word));
    pbl_writel(word, prv_base(nvmem) + offset + i);
  }

  return 0;
}

const struct pbl_nvmem_ops pbl_nvmem_rtc_backup_ops = {
  .reg_read = prv_reg_read,
  .reg_write = prv_reg_write,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_rtc_nvmem)
#include PBL_DT_INSTANCES(sifli_sf32lb58_rtc_nvmem)
#include PBL_DT_INSTANCES(qemu_pebble_rtc_nvmem)
#include PBL_DT_INSTANCES(raspberrypi_rp2350_rtc_nvmem)
#include PBL_DT_INSTANCES(st_stm32_rtc_nvmem)
