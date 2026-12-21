/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/xccela/sf32lb_mpi.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb52_mpi.h>

#define OCTAL MPI_CCR_MODE_OCTAL_DTR
#define NONE  MPI_CCR_MODE_NONE

#define CMD_READ      0x00U
#define CMD_WRITE     0x80U
#define CMD_REG_READ  0x40U
#define CMD_REG_WRITE 0xc0U
#define CMD_RESET     0xffU

static const struct pbl_xccela_sf32lb_mpi *prv_xc(const struct pbl_xccela *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_xccela_sf32lb_mpi, bus);
}

static int prv_enable(const struct pbl_xccela *bus) {
  return pbl_memc_sf32lb_mpi_octal_enable(prv_xc(bus)->mpi);
}

static void prv_disable(const struct pbl_xccela *bus) {
  pbl_memc_sf32lb_mpi_octal_disable(prv_xc(bus)->mpi);
}

static int prv_get_rate(const struct pbl_xccela *bus, uint32_t *rate_hz) {
  return pbl_memc_sf32lb_mpi_octal_get_rate(prv_xc(bus)->mpi, rate_hz);
}

static int prv_configure(const struct pbl_xccela *bus, const struct pbl_xccela_config *cfg,
                         uintptr_t *mem_base) {
  const struct pbl_xccela_sf32lb_mpi *xc = prv_xc(bus);
  const struct pbl_memc_sf32lb_mpi *mpi = xc->mpi;
  const struct pbl_memc_sf32lb_mpi_octal_timing timing = {
    .cs_low_max_ns = cfg->cs_low_max_ns,
    .cs_high_min_ns = cfg->cs_high_min_ns,
    .read_recovery_ns = cfg->read_recovery_ns,
  };
  int ret;

  ret = pbl_memc_sf32lb_mpi_octal_configure(mpi, PBL_MEMC_SF32LB_MPI_OCTAL_XCCELA, &timing,
                                            &xc->data->delays);
  if (ret != 0) {
    return ret;
  }

  xc->data->reg_latency = cfg->reg_latency;

  // The memory-mapped read and write commands
  pbl_writel(pbl_memc_sf32lb_mpi_octal_ccr(cfg->read_latency - 1U, NONE, OCTAL),
             mpi->base + SF32LB52_MPI_HRCCR_OFFSET);
  pbl_writel(pbl_memc_sf32lb_mpi_octal_ccr(cfg->write_latency - 1U, NONE, OCTAL),
             mpi->base + SF32LB52_MPI_HWCCR_OFFSET);
  pbl_writel(PBL_FIELD_PREP(MPI_HCMDR_RCMD_MASK, CMD_READ) |
                 PBL_FIELD_PREP(MPI_HCMDR_WCMD_MASK, CMD_WRITE),
             mpi->base + SF32LB52_MPI_HCMDR_OFFSET);

  // Data goes through the system bus
  *mem_base = mpi->mem_sbus_base;

  return 0;
}

static int prv_reset(const struct pbl_xccela *bus) {
  return pbl_memc_sf32lb_mpi_octal_cmd(prv_xc(bus)->mpi,
                                       pbl_memc_sf32lb_mpi_octal_ccr(0U, OCTAL, NONE) |
                                           PBL_FIELD_PREP(MPI_CCR_ABSIZE_MASK, 1U) |
                                           MPI_CCR_FMODE_WRITE,
                                       CMD_RESET, 0U);
}

static int prv_read_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t *val) {
  const struct pbl_xccela_sf32lb_mpi *xc = prv_xc(bus);
  const uintptr_t base = xc->mpi->base;
  int ret;

  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, 1U), base + SF32LB52_MPI_DLR1_OFFSET);
  ret = pbl_memc_sf32lb_mpi_octal_cmd(
      xc->mpi, pbl_memc_sf32lb_mpi_octal_ccr(xc->data->reg_latency - 1U, NONE, OCTAL), CMD_REG_READ,
      reg);
  *val = (uint8_t)pbl_readl(base + SF32LB52_MPI_DR_OFFSET);

  return ret;
}

static int prv_write_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t val) {
  const struct pbl_memc_sf32lb_mpi *mpi = prv_xc(bus)->mpi;
  const uint32_t ccr = pbl_memc_sf32lb_mpi_octal_ccr(0U, NONE, OCTAL) | MPI_CCR_FMODE_WRITE;

  // The FIFO takes the data only in the direction of the command
  pbl_writel(ccr, mpi->base + SF32LB52_MPI_CCR1_OFFSET);
  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, 1U), mpi->base + SF32LB52_MPI_DLR1_OFFSET);
  pbl_writel(val, mpi->base + SF32LB52_MPI_DR_OFFSET);

  return pbl_memc_sf32lb_mpi_octal_cmd(mpi, ccr, CMD_REG_WRITE, reg);
}

static int prv_wake(const struct pbl_xccela *bus) {
  return pbl_memc_sf32lb_mpi_octal_wake(prv_xc(bus)->mpi);
}

const struct pbl_xccela_ops pbl_xccela_sf32lb_mpi_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .configure = prv_configure,
  .reset = prv_reset,
  .read_reg = prv_read_reg,
  .write_reg = prv_write_reg,
  .wake = prv_wake,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_mpi_xccela)
