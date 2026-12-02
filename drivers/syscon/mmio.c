/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/syscon/driver.h>
#include <pbl/drivers/syscon/mmio.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

static inline uintptr_t prv_base(const struct pbl_syscon *syscon) {
  return PBL_CONTAINER_OF(syscon, const struct pbl_syscon_mmio, syscon)->base;
}

static int prv_read(const struct pbl_syscon *syscon, uint32_t offset, uint32_t *val) {
  *val = pbl_readl(prv_base(syscon) + offset);

  return 0;
}

static int prv_write(const struct pbl_syscon *syscon, uint32_t offset, uint32_t val) {
  pbl_writel(val, prv_base(syscon) + offset);

  return 0;
}

const struct pbl_syscon_ops pbl_syscon_mmio_ops = {
  .read = prv_read,
  .write = prv_write,
};

#include PBL_DT_INSTANCES(syscon_syscon)
