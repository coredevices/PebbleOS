/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/hyperbus/sf32lb_mpi.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_mpi.h>

#define OCTAL MPI_CCR_MODE_OCTAL_DTR

// Command-address byte: read or write, register space, linear burst
#define CA_REG_READ  0xe0U
#define CA_REG_WRITE 0x60U

static const struct pbl_hyperbus_sf32lb_mpi *prv_hb(const struct pbl_hyperbus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_hyperbus_sf32lb_mpi, bus);
}

// The controller takes the word address in two parts, and exchanges register values with their
// bytes swapped
static void prv_reg_addr(uintptr_t base, uint32_t addr, uint32_t *ar) {
  pbl_writel(addr & 0x7U, base + SF32LB52_MPI_ABR1_OFFSET);
  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, 1U), base + SF32LB52_MPI_DLR1_OFFSET);
  *ar = (addr >> 3) << 8;
}

static uint16_t prv_swap(uint16_t val) {
  return (uint16_t)((val << 8) | (val >> 8));
}

static int prv_enable(const struct pbl_hyperbus *bus) {
  return pbl_memc_sf32lb_mpi_octal_enable(prv_hb(bus)->mpi);
}

static void prv_disable(const struct pbl_hyperbus *bus) {
  pbl_memc_sf32lb_mpi_octal_disable(prv_hb(bus)->mpi);
}

static int prv_get_rate(const struct pbl_hyperbus *bus, uint32_t *rate_hz) {
  return pbl_memc_sf32lb_mpi_octal_get_rate(prv_hb(bus)->mpi, rate_hz);
}

static int prv_configure(const struct pbl_hyperbus *bus, const struct pbl_hyperbus_config *cfg,
                         uintptr_t *mem_base) {
  const struct pbl_hyperbus_sf32lb_mpi *hb = prv_hb(bus);
  const struct pbl_memc_sf32lb_mpi *mpi = hb->mpi;
  const struct pbl_memc_sf32lb_mpi_octal_timing timing = {
    .cs_low_max_ns = cfg->cs_low_max_ns,
    .cs_high_min_ns = cfg->cs_high_min_ns,
    .read_recovery_ns = cfg->read_recovery_ns,
  };
  uint32_t ccr;
  int ret;

  ret = pbl_memc_sf32lb_mpi_octal_configure(mpi, PBL_MEMC_SF32LB_MPI_OCTAL_HYPERBUS, &timing,
                                            &hb->data->delays);
  if (ret != 0) {
    return ret;
  }

  // The memory-mapped read and write commands
  hb->data->latency = cfg->latency;
  ccr = pbl_memc_sf32lb_mpi_octal_ccr(cfg->latency - 1U, OCTAL, OCTAL);
  pbl_writel(ccr, mpi->base + SF32LB52_MPI_HRCCR_OFFSET);
  pbl_writel(ccr, mpi->base + SF32LB52_MPI_HWCCR_OFFSET);

  // Data goes through the system bus
  *mem_base = mpi->mem_sbus_base;

  return 0;
}

static int prv_read_reg(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t *val) {
  const struct pbl_hyperbus_sf32lb_mpi *hb = prv_hb(bus);
  const uintptr_t base = hb->mpi->base;
  uint32_t ar;
  int ret;

  prv_reg_addr(base, addr, &ar);
  ret = pbl_memc_sf32lb_mpi_octal_cmd(
      hb->mpi, pbl_memc_sf32lb_mpi_octal_ccr(hb->data->latency - 1U, OCTAL, OCTAL), CA_REG_READ,
      ar);
  *val = prv_swap((uint16_t)pbl_readl(base + SF32LB52_MPI_DR_OFFSET));

  return ret;
}

static int prv_write_reg(const struct pbl_hyperbus *bus, uint32_t addr, uint16_t val) {
  const struct pbl_memc_sf32lb_mpi *mpi = prv_hb(bus)->mpi;
  uint32_t ar;

  prv_reg_addr(mpi->base, addr, &ar);
  pbl_writel(prv_swap(val), mpi->base + SF32LB52_MPI_DR_OFFSET);

  return pbl_memc_sf32lb_mpi_octal_cmd(
      mpi, pbl_memc_sf32lb_mpi_octal_ccr(0U, OCTAL, OCTAL) | MPI_CCR_FMODE_WRITE, CA_REG_WRITE, ar);
}

static int prv_wake(const struct pbl_hyperbus *bus) {
  return pbl_memc_sf32lb_mpi_octal_wake(prv_hb(bus)->mpi);
}

const struct pbl_hyperbus_ops pbl_hyperbus_sf32lb_mpi_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .configure = prv_configure,
  .read_reg = prv_read_reg,
  .write_reg = prv_write_reg,
  .wake = prv_wake,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_mpi_hyperbus)
#include PBL_DT_INSTANCES(sifli_sf32lb57_mpi_hyperbus)
