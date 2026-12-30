/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/nvmem/pac55xx_info.h>
#include <pbl/util/misc.h>

// The pages are read as any other flash, and never written: INFO-2 holds the fuses that lock the
// debug port for good
static int prv_reg_read(const struct pbl_nvmem *nvmem, unsigned int offset, void *val,
                        size_t bytes) {
  const struct pbl_nvmem_pac55xx_info *info =
      PBL_CONTAINER_OF(nvmem, const struct pbl_nvmem_pac55xx_info, nvmem);

  memcpy(val, (const void *)(info->base + offset), bytes);

  return 0;
}

const struct pbl_nvmem_ops pbl_nvmem_pac55xx_info_ops = {
  .reg_read = prv_reg_read,
};

#include PBL_DT_INSTANCES(qorvo_pac55723_info_nvmem)
