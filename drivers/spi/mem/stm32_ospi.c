/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/mem/stm32_ospi.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#include <hardware/stm32_octospi.h>

// Long enough for the longest operation the FIFO waits for, at the lowest clock
#define TIMEOUT_US 100000U

// 2 ^ (DEVSIZE + 1) bytes: the whole address space, so that no address is out of range
#define DEVSIZE_MAX 31U

// Chip select high for 2 cycles between commands
#define CSHT 1U

static const struct pbl_spi_mem_stm32_ospi *prv_ospi(const struct pbl_spi_mem *mem) {
  return PBL_CONTAINER_OF(mem, const struct pbl_spi_mem_stm32_ospi, mem);
}

static inline uint32_t prv_getreg(const struct pbl_spi_mem_stm32_ospi *ospi, uint32_t offset) {
  return pbl_readl(ospi->base + offset);
}

static inline void prv_putreg(const struct pbl_spi_mem_stm32_ospi *ospi, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, ospi->base + offset);
}

// The mode field of a bus width: 1, 2, 4 and 8 lines are modes 1 to 4
static uint32_t prv_mode(uint8_t buswidth) {
  return (uint32_t)PBL_CTZ(buswidth) + 1U;
}

static bool prv_buswidth_ok(uint8_t buswidth) {
  return buswidth == 1U || buswidth == 2U || buswidth == 4U || buswidth == 8U;
}

static bool prv_supports_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  if (!prv_buswidth_ok(op->cmd.buswidth)) {
    return false;
  }

  if (op->addr.nbytes > 4U || (op->addr.nbytes > 0U && !prv_buswidth_ok(op->addr.buswidth))) {
    return false;
  }

  if (op->dummy.nbytes > 0U && (!prv_buswidth_ok(op->dummy.buswidth) ||
                                op->dummy.nbytes * 8U / op->dummy.buswidth > OCTOSPI_DCYC_MAX)) {
    return false;
  }

  return op->data.dir == PBL_SPI_MEM_NO_DATA || prv_buswidth_ok(op->data.buswidth);
}

static int prv_wait(const struct pbl_spi_mem_stm32_ospi *ospi, uint32_t mask) {
  return PBL_POLL_BUSY_US((prv_getreg(ospi, STM32_OCTOSPI_SR_OFFSET) & mask) != 0U, 0U, TIMEOUT_US);
}

static int prv_exec_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  const struct pbl_spi_mem_stm32_ospi *ospi = prv_ospi(mem);
  bool read = op->data.dir == PBL_SPI_MEM_DATA_IN;
  size_t nbytes = op->data.dir != PBL_SPI_MEM_NO_DATA ? op->data.nbytes : 0U;
  uintptr_t dr = ospi->base + STM32_OCTOSPI_DR_OFFSET;
  uint32_t ccr;
  int ret;

  ret = PBL_POLL_BUSY_US((prv_getreg(ospi, STM32_OCTOSPI_SR_OFFSET) & OCTOSPI_SR_BUSY) == 0U, 0U,
                         TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(ospi, STM32_OCTOSPI_FCR_OFFSET, OCTOSPI_FCR_ALL);
  pbl_modifyl(
      OCTOSPI_CR_FMODE_MASK,
      PBL_FIELD_PREP(OCTOSPI_CR_FMODE_MASK, read ? OCTOSPI_CR_FMODE_READ : OCTOSPI_CR_FMODE_WRITE),
      ospi->base + STM32_OCTOSPI_CR_OFFSET);

  ccr = PBL_FIELD_PREP(OCTOSPI_CCR_IMODE_MASK, prv_mode(op->cmd.buswidth));
  if (op->addr.nbytes > 0U) {
    ccr |= PBL_FIELD_PREP(OCTOSPI_CCR_ADMODE_MASK, prv_mode(op->addr.buswidth)) |
           PBL_FIELD_PREP(OCTOSPI_CCR_ADSIZE_MASK, op->addr.nbytes - 1U);
  }
  if (nbytes > 0U) {
    ccr |= PBL_FIELD_PREP(OCTOSPI_CCR_DMODE_MASK, prv_mode(op->data.buswidth));
    prv_putreg(ospi, STM32_OCTOSPI_DLR_OFFSET, (uint32_t)nbytes - 1U);
  }

  prv_putreg(ospi, STM32_OCTOSPI_CCR_OFFSET, ccr);
  prv_putreg(ospi, STM32_OCTOSPI_TCR_OFFSET,
             OCTOSPI_TCR_SSHIFT |
                 (op->dummy.nbytes > 0U ? PBL_FIELD_PREP(OCTOSPI_TCR_DCYC_MASK,
                                                         op->dummy.nbytes * 8U / op->dummy.buswidth)
                                        : 0U));

  // The operation starts on the last of these writes it needs, or on the first data written
  prv_putreg(ospi, STM32_OCTOSPI_IR_OFFSET, op->cmd.opcode);
  if (op->addr.nbytes > 0U) {
    prv_putreg(ospi, STM32_OCTOSPI_AR_OFFSET, op->addr.val);
  }

  // The FIFO threshold is one byte: FTF means a byte to read, or room for one to write
  for (size_t i = 0U; i < nbytes; i++) {
    ret = prv_wait(ospi, OCTOSPI_SR_FTF);
    if (ret != 0) {
      break;
    }
    if (read) {
      ((uint8_t *)op->data.buf.in)[i] = pbl_readb(dr);
    } else {
      pbl_writeb(((const uint8_t *)op->data.buf.out)[i], dr);
    }
  }

  if (ret == 0) {
    ret = prv_wait(ospi, OCTOSPI_SR_TCF);
  }

  if (ret != 0) {
    pbl_modifyl(0U, OCTOSPI_CR_ABORT, ospi->base + STM32_OCTOSPI_CR_OFFSET);
    (void)PBL_POLL_BUSY_US((prv_getreg(ospi, STM32_OCTOSPI_CR_OFFSET) & OCTOSPI_CR_ABORT) == 0U, 0U,
                           TIMEOUT_US);
  } else if ((prv_getreg(ospi, STM32_OCTOSPI_SR_OFFSET) & OCTOSPI_SR_TEF) != 0U) {
    ret = -EIO;
  }

  prv_putreg(ospi, STM32_OCTOSPI_FCR_OFFSET, OCTOSPI_FCR_ALL);

  return ret;
}

static int prv_init(const struct pbl_spi_mem *mem) {
  const struct pbl_spi_mem_stm32_ospi *ospi = prv_ospi(mem);
  uint64_t rate_mhz;
  uint32_t clk_hz;
  uint32_t prescaler;
  int ret;

  ret = pbl_clk_enable(&ospi->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&ospi->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&ospi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  clk_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  prescaler = PBL_DIV_ROUND_UP(clk_hz, ospi->max_freq_hz);
  if (prescaler == 0U || prescaler > 256U) {
    return -EINVAL;
  }

  prv_putreg(ospi, STM32_OCTOSPI_CR_OFFSET, 0U);
  prv_putreg(ospi, STM32_OCTOSPI_DCR1_OFFSET,
             PBL_FIELD_PREP(OCTOSPI_DCR1_MTYP_MASK, OCTOSPI_DCR1_MTYP_STANDARD) |
                 PBL_FIELD_PREP(OCTOSPI_DCR1_DEVSIZE_MASK, DEVSIZE_MAX) |
                 PBL_FIELD_PREP(OCTOSPI_DCR1_CSHT_MASK, CSHT) | OCTOSPI_DCR1_DLYBYP);
  prv_putreg(ospi, STM32_OCTOSPI_DCR2_OFFSET,
             PBL_FIELD_PREP(OCTOSPI_DCR2_PRESCALER_MASK, prescaler - 1U));
  prv_putreg(ospi, STM32_OCTOSPI_CR_OFFSET, OCTOSPI_CR_EN);

  return 0;
}

const struct pbl_spi_mem_ops pbl_spi_mem_stm32_ospi_ops = {
  .init = prv_init,
  .supports_op = prv_supports_op,
  .exec_op = prv_exec_op,
};

#include PBL_DT_INSTANCES(st_stm32l5_ospi)
