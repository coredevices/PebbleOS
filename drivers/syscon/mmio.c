/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/syscon/driver.h>
#include <pbl/drivers/syscon/mmio.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>

static inline const struct pbl_syscon_mmio *prv_mmio(const struct pbl_syscon *syscon) {
  return PBL_CONTAINER_OF(syscon, const struct pbl_syscon_mmio, syscon);
}

static int prv_read(const struct pbl_syscon *syscon, uint32_t offset, uint32_t *val) {
  const struct pbl_syscon_mmio *mmio = prv_mmio(syscon);

  switch (mmio->io_width) {
    case 1U:
      *val = pbl_readb(mmio->base + offset);
      break;
    case 2U:
      *val = pbl_readw(mmio->base + offset);
      break;
    default:
      *val = pbl_readl(mmio->base + offset);
      break;
  }

  return 0;
}

static int prv_write(const struct pbl_syscon *syscon, uint32_t offset, uint32_t val) {
  const struct pbl_syscon_mmio *mmio = prv_mmio(syscon);

  switch (mmio->io_width) {
    case 1U:
      pbl_writeb((uint8_t)val, mmio->base + offset);
      break;
    case 2U:
      pbl_writew((uint16_t)val, mmio->base + offset);
      break;
    default:
      pbl_writel(val, mmio->base + offset);
      break;
  }

  return 0;
}

const struct pbl_syscon_ops pbl_syscon_mmio_ops = {
  .read = prv_read,
  .write = prv_write,
};

#include PBL_DT_INSTANCES(syscon_syscon)
