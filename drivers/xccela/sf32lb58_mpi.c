/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/xccela/sf32lb58_mpi.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/sf32lb52_mpi.h>
#include <hardware/sf32lb58_mpi.h>

#define OCTAL MPI_CCR_MODE_OCTAL_DTR

#define CMD_READ      0x00U
#define CMD_WRITE     0x80U
#define CMD_REG_READ  0x40U
#define CMD_REG_WRITE 0xc0U
#define CMD_RESET     0xffU

#define ALT_BYTE     0xffU
#define CMD_INTERVAL 0x50005000U
#define TIMEOUT      0xffU
#define ROW_BOUNDARY 7U
#define CS_LOW_MIN   6U
// Of the wake-up pulse
#define WAKE_DUMMY 7U

// The bus runs at half the controller clock, in DDR
#define BUS_DIV 1U

#define CMD_TIMEOUT_US 1000U
// Kept off the longest CS low time
#define CS_LOW_MARGIN 10U

// The SCK and DQS delays the vendor sets, up to a bus rate
static const struct {
  uint32_t max_hz;
  uint8_t delay;
} s_delays[] = {
  {24000000U, 15U},
  {120000000U, 14U},
  {144000000U, 10U},
  {168000000U, 7U},
};

static const struct pbl_xccela_sf32lb58_mpi *prv_xc(const struct pbl_xccela *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_xccela_sf32lb58_mpi, bus);
}

static uint32_t prv_ccr(uint32_t dcyc) {
  return PBL_FIELD_PREP(MPI_CCR_IMODE_MASK, OCTAL) | PBL_FIELD_PREP(MPI_CCR_ADMODE_MASK, OCTAL) |
         PBL_FIELD_PREP(MPI_CCR_ADSIZE_MASK, MPI_CCR_ADSIZE_4) |
         PBL_FIELD_PREP(MPI_CCR_DCYC_MASK, dcyc) | PBL_FIELD_PREP(MPI_CCR_DMODE_MASK, OCTAL);
}

static int prv_cmd(uintptr_t base, uint32_t ccr, uint8_t opcode, uint32_t addr) {
  int ret;

  pbl_writel(ccr, base + SF32LB52_MPI_CCR1_OFFSET);
  pbl_writel(addr, base + SF32LB52_MPI_AR1_OFFSET);
  pbl_writel(opcode, base + SF32LB52_MPI_CMDR1_OFFSET);
  ret = PBL_POLL_BUSY_US((pbl_readl(base + SF32LB52_MPI_SR_OFFSET) & MPI_SR_TCF) != 0U, 0U,
                         CMD_TIMEOUT_US);
  pbl_writel(MPI_SCR_TCFC, base + SF32LB52_MPI_SCR_OFFSET);

  return ret;
}

static int prv_clk_rate(const struct pbl_memc_sf32lb_mpi *mpi, uint32_t *rate_hz) {
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_get_rate(&mpi->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  *rate_hz = (uint32_t)(rate_mhz / 1000U) / BUS_DIV;

  return 0;
}

static int prv_enable(const struct pbl_xccela *bus) {
  const struct pbl_memc_sf32lb_mpi *mpi = prv_xc(bus)->mpi;
  const uintptr_t base = mpi->base;
  int ret;

  ret = pbl_memc_sf32lb_mpi_prepare(mpi);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&mpi->clk);
  if (ret != 0) {
    return ret;
  }

  pbl_writel(ALT_BYTE, base + SF32LB52_MPI_ABR1_OFFSET);
  pbl_writel(ALT_BYTE, base + SF32LB52_MPI_HRABR_OFFSET);
  pbl_writel(CMD_INTERVAL, base + SF32LB52_MPI_CIR_OFFSET);
  pbl_writel(TIMEOUT, base + SF32LB52_MPI_TIMR_OFFSET);
  pbl_writel(BUS_DIV, base + SF32LB52_MPI_PSCLR_OFFSET);
  pbl_modifyl(MPI_CR_DFM | MPI_CR_MX16, MPI_CR_EN | MPI_CR_OPIE, base + SF32LB52_MPI_CR_OFFSET);

  return 0;
}

static void prv_disable(const struct pbl_xccela *bus) {
  (void)pbl_clk_disable(&prv_xc(bus)->mpi->clk);
}

static int prv_get_rate(const struct pbl_xccela *bus, uint32_t *rate_hz) {
  int ret;

  ret = prv_clk_rate(prv_xc(bus)->mpi, rate_hz);
  if (ret != 0) {
    return ret;
  }
  *rate_hz /= 2U;

  return 0;
}

static int prv_delay(uint32_t bus_hz, uint8_t *delay) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_delays); i++) {
    if (bus_hz <= s_delays[i].max_hz) {
      *delay = s_delays[i].delay;
      return 0;
    }
  }

  return -ERANGE;
}

// Clock cycles covering a time, less the one the controller adds
static uint32_t prv_cycles(uint32_t ns, uint32_t rate_hz) {
  return (uint32_t)PBL_DIV_ROUND_UP((uint64_t)ns * rate_hz, PBL_NSEC_PER_SEC) - 1U;
}

static int prv_configure(const struct pbl_xccela *bus, const struct pbl_xccela_config *cfg,
                         uintptr_t *mem_base) {
  const struct pbl_xccela_sf32lb58_mpi *xc = prv_xc(bus);
  const struct pbl_memc_sf32lb_mpi *mpi = xc->mpi;
  const uintptr_t base = mpi->base;
  uint32_t rate_hz;
  uint32_t cs_low_max;
  uint8_t delay;
  int ret;

  ret = prv_clk_rate(mpi, &rate_hz);
  if (ret != 0) {
    return ret;
  }

  ret = prv_delay(rate_hz / 2U, &delay);
  if (ret != 0) {
    return ret;
  }

  cs_low_max =
      (uint32_t)(((uint64_t)cfg->cs_low_max_ns * rate_hz) / PBL_NSEC_PER_SEC) - CS_LOW_MARGIN;
  pbl_writel(PBL_FIELD_PREP(MPI_DCR_CSLMIN_MASK, CS_LOW_MIN) |
                 PBL_FIELD_PREP(MPI_DCR_CSLMAX_MASK, cs_low_max) |
                 PBL_FIELD_PREP(MPI_DCR_CSHMIN_MASK, prv_cycles(cfg->cs_high_min_ns, rate_hz)) |
                 PBL_FIELD_PREP(MPI_DCR_TRCMIN_MASK, prv_cycles(cfg->read_recovery_ns, rate_hz)) |
                 PBL_FIELD_PREP(MPI_DCR_RBSIZE_MASK, ROW_BOUNDARY) | MPI_DCR_DQSE | MPI_DCR_FIXLAT,
             base + SF32LB52_MPI_DCR_OFFSET);
  pbl_modifyl(
      SF32LB58_MPI_MISCR_DQSDLY_MASK | SF32LB58_MPI_MISCR_SCKDLY_MASK | SF32LB58_MPI_MISCR_SCKINV,
      PBL_FIELD_PREP(SF32LB58_MPI_MISCR_DQSDLY_MASK, delay) |
          PBL_FIELD_PREP(SF32LB58_MPI_MISCR_SCKDLY_MASK, delay),
      base + SF32LB52_MPI_MISCR_OFFSET);

  // The memory-mapped read and write commands
  xc->data->reg_latency = cfg->reg_latency;
  pbl_writel(PBL_FIELD_PREP(MPI_HCMDR_RCMD_MASK, CMD_READ) |
                 PBL_FIELD_PREP(MPI_HCMDR_WCMD_MASK, CMD_WRITE),
             base + SF32LB52_MPI_HCMDR_OFFSET);
  pbl_writel(prv_ccr(cfg->read_latency - 1U), base + SF32LB52_MPI_HRCCR_OFFSET);
  pbl_writel(prv_ccr(cfg->write_latency - 1U), base + SF32LB52_MPI_HWCCR_OFFSET);

  // Data goes through the system bus
  *mem_base = mpi->mem_sbus_base;

  return 0;
}

static int prv_set_width(const struct pbl_xccela *bus, uint8_t width) {
  if (width != 8U && width != 16U) {
    return -EINVAL;
  }

  pbl_modifyl(MPI_CR_MX16, width == 16U ? MPI_CR_MX16 : 0U,
              prv_xc(bus)->mpi->base + SF32LB52_MPI_CR_OFFSET);

  return 0;
}

static int prv_read_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t *val) {
  const struct pbl_xccela_sf32lb58_mpi *xc = prv_xc(bus);
  const uintptr_t base = xc->mpi->base;
  int ret;

  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, 1U), base + SF32LB52_MPI_DLR1_OFFSET);
  ret = prv_cmd(base, prv_ccr(xc->data->reg_latency - 1U), CMD_REG_READ, reg);
  *val = (uint8_t)pbl_readl(base + SF32LB52_MPI_DR_OFFSET);

  return ret;
}

static int prv_write_reg(const struct pbl_xccela *bus, uint8_t reg, uint8_t val) {
  const uintptr_t base = prv_xc(bus)->mpi->base;

  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, 1U), base + SF32LB52_MPI_DLR1_OFFSET);
  pbl_writel(val, base + SF32LB52_MPI_DR_OFFSET);

  return prv_cmd(base, prv_ccr(0U) | MPI_CCR_FMODE_WRITE, CMD_REG_WRITE, reg);
}

static int prv_reset(const struct pbl_xccela *bus) {
  // The command, and clocks for the memory to take it, with no data
  const uint32_t ccr = PBL_FIELD_PREP(MPI_CCR_IMODE_MASK, OCTAL) |
                       PBL_FIELD_PREP(MPI_CCR_ADMODE_MASK, OCTAL) |
                       PBL_FIELD_PREP(MPI_CCR_ADSIZE_MASK, MPI_CCR_ADSIZE_4) |
                       PBL_FIELD_PREP(MPI_CCR_ABMODE_MASK, OCTAL) |
                       PBL_FIELD_PREP(MPI_CCR_ABSIZE_MASK, 1U) | MPI_CCR_FMODE_WRITE;

  return prv_cmd(prv_xc(bus)->mpi->base, ccr, CMD_RESET, 0U);
}

// A dummy write, which the memory ignores, gives the pulse
static int prv_wake(const struct pbl_xccela *bus) {
  const uintptr_t base = prv_xc(bus)->mpi->base;

  pbl_modifyl(MPI_CR_DFM, MPI_CR_EN | MPI_CR_OPIE, base + SF32LB52_MPI_CR_OFFSET);
  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, 3U), base + SF32LB52_MPI_DLR1_OFFSET);
  pbl_writel(0U, base + SF32LB52_MPI_DR_OFFSET);

  return prv_cmd(base, prv_ccr(WAKE_DUMMY) | MPI_CCR_FMODE_WRITE, 0U, 0U);
}

const struct pbl_xccela_ops pbl_xccela_sf32lb58_mpi_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .configure = prv_configure,
  .set_width = prv_set_width,
  .read_reg = prv_read_reg,
  .write_reg = prv_write_reg,
  .reset = prv_reset,
  .wake = prv_wake,
};

#include PBL_DT_INSTANCES(sifli_sf32lb58_mpi_xccela)
