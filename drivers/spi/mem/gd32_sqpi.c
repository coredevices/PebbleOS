/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/mem/gd32_sqpi.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <hardware/gd32_sqpi.h>

#define ADDR_MAX_BYTES 3U
#define DATA_MAX_BYTES 4U

// The clock is taken as the bus clock divided by the field, the slower of its two readings
#define CLKDIV_MIN 1U

#define TIMEOUT_US 10000U

struct mode {
  uint8_t addr;
  uint8_t data;
  uint8_t mode;
};

// Lines of the address and the data; the command goes on one
static const struct mode s_modes[] = {
  {1U, 1U, SQPI_CMD_MODE_SSS}, {1U, 2U, SQPI_CMD_MODE_SSD}, {2U, 2U, SQPI_CMD_MODE_SDD},
  {1U, 4U, SQPI_CMD_MODE_SSQ}, {4U, 4U, SQPI_CMD_MODE_SQQ},
};

static const struct pbl_spi_mem_gd32_sqpi *prv_sqpi(const struct pbl_spi_mem *mem) {
  return PBL_CONTAINER_OF(mem, const struct pbl_spi_mem_gd32_sqpi, mem);
}

static bool prv_has_data(const struct pbl_spi_mem_op *op) {
  return op->data.dir != PBL_SPI_MEM_NO_DATA;
}

static uint32_t prv_wait_cycles(const struct pbl_spi_mem_op *op) {
  return op->dummy.nbytes > 0U ? op->dummy.nbytes * 8U / op->dummy.buswidth : 0U;
}

// A phase an operation lacks takes the lines of the other one
static int prv_mode(const struct pbl_spi_mem_op *op, uint32_t *mode) {
  uint8_t addr = op->addr.nbytes > 0U ? op->addr.buswidth : 0U;
  uint8_t data = prv_has_data(op) ? op->data.buswidth : PBL_MAX(addr, 1U);

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_modes); i++) {
    if ((addr == 0U || s_modes[i].addr == addr) && s_modes[i].data == data) {
      *mode = s_modes[i].mode;
      return 0;
    }
  }

  return -ENOTSUP;
}

// As much as an access to the window carries from an address
static size_t prv_chunk(uint32_t addr, size_t nbytes) {
  if (nbytes >= 4U && (addr & 0x3U) == 0U) {
    return 4U;
  }

  return nbytes >= 2U && (addr & 0x1U) == 0U ? 2U : 1U;
}

static bool prv_supports_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  const struct pbl_spi_mem_gd32_sqpi *sqpi = prv_sqpi(mem);
  uint32_t mode;

  if (op->addr.nbytes > 0U && op->addr.buswidth > sqpi->tx_width) {
    return false;
  }

  if (prv_has_data(op) &&
      op->data.buswidth > (op->data.dir == PBL_SPI_MEM_DATA_IN ? sqpi->rx_width : sqpi->tx_width)) {
    return false;
  }

  if (op->cmd.buswidth != 1U || op->addr.nbytes > ADDR_MAX_BYTES || prv_mode(op, &mode) != 0) {
    return false;
  }

  if (prv_wait_cycles(op) > PBL_FIELD_GET(SQPI_CMD_WAITCYCLE_MASK, SQPI_CMD_WAITCYCLE_MASK)) {
    return false;
  }

  // The last byte of the address goes as data, on as many lines
  if (!prv_has_data(op)) {
    return op->dummy.nbytes == 0U && (op->addr.nbytes == 0U || mode == SQPI_CMD_MODE_SSS);
  }

  if (op->addr.nbytes > 0U) {
    return true;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    return op->data.nbytes == prv_chunk(0U, op->data.nbytes);
  }

  return op->data.nbytes <= DATA_MAX_BYTES;
}

static int prv_adjust_op_size(const struct pbl_spi_mem *mem, struct pbl_spi_mem_op *op) {
  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    op->data.nbytes = prv_chunk(op->addr.nbytes > 0U ? op->addr.val : 0U, op->data.nbytes);
  }

  return 0;
}

static void prv_setup(const struct pbl_spi_mem_gd32_sqpi *sqpi, uint32_t offset, uint32_t opcode,
                      uint32_t mode, uint32_t wait_cycles, uint32_t addr_bits) {
  pbl_modifyl(SQPI_INIT_ADDRBIT_MASK, PBL_FIELD_PREP(SQPI_INIT_ADDRBIT_MASK, addr_bits),
              sqpi->base + GD32_SQPI_INIT_OFFSET);
  pbl_writel(PBL_FIELD_PREP(SQPI_CMD_CMD_MASK, opcode) | PBL_FIELD_PREP(SQPI_CMD_MODE_MASK, mode) |
                 PBL_FIELD_PREP(SQPI_CMD_WAITCYCLE_MASK, wait_cycles),
             sqpi->base + offset);
}

// The first byte on the wire is the least significant one of an access
static void prv_read(uintptr_t addr, uint8_t *buf, size_t nbytes) {
  if (nbytes == 4U) {
    pbl_put_le32(pbl_readl(addr), buf);
  } else if (nbytes == 2U) {
    pbl_put_le16(pbl_readw(addr), buf);
  } else {
    *buf = pbl_readb(addr);
  }
}

static void prv_write(uintptr_t addr, const uint8_t *buf, size_t nbytes) {
  if (nbytes == 4U) {
    pbl_writel(pbl_get_le32(buf), addr);
  } else if (nbytes == 2U) {
    pbl_writew(pbl_get_le16(buf), addr);
  } else {
    pbl_writeb(*buf, addr);
  }
}

static int prv_exec_in(const struct pbl_spi_mem_gd32_sqpi *sqpi, const struct pbl_spi_mem_op *op,
                       uint32_t mode) {
  uint8_t *buf = op->data.buf.in;
  size_t left = op->data.nbytes;
  uint32_t addr = op->addr.val;

  prv_setup(sqpi, GD32_SQPI_RCMD_OFFSET, op->cmd.opcode, mode, prv_wait_cycles(op),
            op->addr.nbytes * 8U);

  // Without address, the bytes past the last one are read and dropped
  if (op->addr.nbytes == 0U) {
    uint8_t data[DATA_MAX_BYTES];

    prv_read(sqpi->window, data, left == 3U ? 4U : left);
    memcpy(buf, data, left);
    return 0;
  }

  while (left > 0U) {
    size_t len = prv_chunk(addr, left);

    prv_read(sqpi->window + addr, buf, len);
    addr += len;
    buf += len;
    left -= len;
  }

  return 0;
}

static int prv_exec_out(const struct pbl_spi_mem_gd32_sqpi *sqpi, const struct pbl_spi_mem_op *op,
                        uint32_t mode) {
  uint32_t addr = op->addr.nbytes > 0U ? op->addr.val : 0U;

  if (op->data.nbytes != prv_chunk(addr, op->data.nbytes)) {
    return -EINVAL;
  }

  prv_setup(sqpi, GD32_SQPI_WCMD_OFFSET, op->cmd.opcode, mode, prv_wait_cycles(op),
            op->addr.nbytes * 8U);
  prv_write(sqpi->window + addr, op->data.buf.out, op->data.nbytes);

  return 0;
}

static int prv_exec_no_data(const struct pbl_spi_mem_gd32_sqpi *sqpi,
                            const struct pbl_spi_mem_op *op) {
  uintptr_t wcmd = sqpi->base + GD32_SQPI_WCMD_OFFSET;

  prv_setup(sqpi, GD32_SQPI_WCMD_OFFSET, op->cmd.opcode, SQPI_CMD_MODE_SSS, 0U,
            op->addr.nbytes > 0U ? (op->addr.nbytes - 1U) * 8U : 0U);

  if (op->addr.nbytes > 0U) {
    pbl_writeb((uint8_t)op->addr.val, sqpi->window + (op->addr.val >> 8));
    return 0;
  }

  pbl_modifyl(0U, SQPI_WCMD_SCMD, wcmd);

  return PBL_POLL_BUSY_US((pbl_readl(wcmd) & SQPI_WCMD_SCMD) == 0U, 0U, TIMEOUT_US);
}

static int prv_exec_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  const struct pbl_spi_mem_gd32_sqpi *sqpi = prv_sqpi(mem);
  uint32_t mode;
  int ret;

  if (!prv_supports_op(mem, op)) {
    return -ENOTSUP;
  }

  ret = prv_mode(op, &mode);
  if (ret != 0) {
    return ret;
  }

  switch (op->data.dir) {
    case PBL_SPI_MEM_DATA_IN:
      return prv_exec_in(sqpi, op, mode);
    case PBL_SPI_MEM_DATA_OUT:
      return prv_exec_out(sqpi, op, mode);
    default:
      return prv_exec_no_data(sqpi, op);
  }
}

static int prv_init(const struct pbl_spi_mem *mem) {
  const struct pbl_spi_mem_gd32_sqpi *sqpi = prv_sqpi(mem);
  uint64_t rate_millihz;
  uint32_t div;
  int ret;

  if (sqpi->max_freq_hz == 0U) {
    return -EINVAL;
  }

  ret = pbl_clk_enable(&sqpi->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&sqpi->clk, &rate_millihz);
  if (ret != 0) {
    (void)pbl_clk_disable(&sqpi->clk);
    return ret;
  }

  div = PBL_DIV_ROUND_UP((uint32_t)(rate_millihz / PBL_MILLIHZ_PER_HZ), sqpi->max_freq_hz);
  div = PBL_MAX(div, CLKDIV_MIN);
  if (div > PBL_FIELD_GET(SQPI_INIT_CLKDIV_MASK, SQPI_INIT_CLKDIV_MASK)) {
    (void)pbl_clk_disable(&sqpi->clk);
    return -EINVAL;
  }

  pbl_writel(PBL_FIELD_PREP(SQPI_INIT_CMDBIT_MASK, SQPI_INIT_CMDBIT_8) |
                 PBL_FIELD_PREP(SQPI_INIT_CLKDIV_MASK, div),
             sqpi->base + GD32_SQPI_INIT_OFFSET);

  ret = pbl_pinctrl_select_state(&sqpi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    (void)pbl_clk_disable(&sqpi->clk);
    return ret;
  }

  return 0;
}

const struct pbl_spi_mem_ops pbl_spi_mem_gd32_sqpi_ops = {
  .init = prv_init,
  .supports_op = prv_supports_op,
  .adjust_op_size = prv_adjust_op_size,
  .exec_op = prv_exec_op,
};

#include PBL_DT_INSTANCES(gd_gd32e507_sqpi)
