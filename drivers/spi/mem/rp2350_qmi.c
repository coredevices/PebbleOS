/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/mem/rp2350_qmi.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/section.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_qmi.h>

#define DIRECT_TARGET_HZ 15000000U
#define DIRECT_MIN_DIV   2U
#define DIRECT_MAX_DIV   255U
#define M0_MIN_DIV       1U
#define M0_MAX_DIV       255U
#define DESELECT_NS      100U
#define CHECK_WORDS      8U

// Write data is staged here: the source may live in the XIP flash being programmed
static uint8_t s_bounce[256];

struct qmi_op {
  uint32_t addr;
  uint8_t opcode;
  uint8_t cmd_iwidth;
  uint8_t addr_iwidth;
  uint8_t dummy_iwidth;
  uint8_t data_iwidth;
  uint8_t addr_nbytes;
  uint8_t dummy_nbytes;
};

static PBL_ALWAYS_INLINE const struct pbl_spi_mem_rp2350_qmi *prv_qmi(
    const struct pbl_spi_mem *mem) {
  return PBL_CONTAINER_OF(mem, const struct pbl_spi_mem_rp2350_qmi, mem);
}

static PBL_ALWAYS_INLINE uint8_t prv_width(uint8_t buswidth) {
  switch (buswidth) {
    case 2U:
      return RP2350_QMI_WIDTH_DUAL;
    case 4U:
      return RP2350_QMI_WIDTH_QUAD;
    default:
      return RP2350_QMI_WIDTH_SINGLE;
  }
}

static bool prv_width_ok(uint8_t buswidth) {
  return buswidth == 1U || buswidth == 2U || buswidth == 4U;
}

static PBL_ALWAYS_INLINE struct qmi_op prv_encode(const struct pbl_spi_mem_op *op) {
  return (struct qmi_op){
    .addr = op->addr.val,
    .opcode = op->cmd.opcode,
    .cmd_iwidth = prv_width(op->cmd.buswidth),
    .addr_iwidth = prv_width(op->addr.buswidth),
    .dummy_iwidth = prv_width(op->dummy.buswidth),
    .data_iwidth = prv_width(op->data.buswidth),
    .addr_nbytes = op->addr.nbytes,
    .dummy_nbytes = op->dummy.nbytes,
  };
}

static bool prv_supports_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  if (!prv_width_ok(op->cmd.buswidth)) {
    return false;
  }

  if (op->addr.nbytes > 4U || (op->addr.nbytes != 0U && !prv_width_ok(op->addr.buswidth))) {
    return false;
  }

  if (op->dummy.nbytes != 0U && !prv_width_ok(op->dummy.buswidth)) {
    return false;
  }

  return op->data.dir == PBL_SPI_MEM_NO_DATA || prv_width_ok(op->data.buswidth);
}

static int prv_adjust_op_size(const struct pbl_spi_mem *mem, struct pbl_spi_mem_op *op) {
  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    op->data.nbytes = PBL_MIN(op->data.nbytes, sizeof(s_bounce));
  }

  return 0;
}

// Functions below run in RAM and inline every helper they call: while QMI direct
// mode is enabled or flash is busy, XIP accesses to flash are illegal.

static PBL_ALWAYS_INLINE void prv_isb(void) {
  __asm__ volatile("isb" ::: "memory");
}

static PBL_ALWAYS_INLINE void prv_delay_cycles(uint32_t cycles) {
  const uint32_t start = pbl_cycle_get_32();

  while ((pbl_cycle_get_32() - start) < cycles) {
  }
}

static PBL_ALWAYS_INLINE void prv_direct_enter(uintptr_t base, uint32_t csr) {
  pbl_writel(csr, base + RP2350_QMI_DIRECT_CSR_OFFSET);
  while ((pbl_readl(base + RP2350_QMI_DIRECT_CSR_OFFSET) & RP2350_QMI_DIRECT_CSR_BUSY) != 0U) {
  }
}

static PBL_ALWAYS_INLINE void prv_direct_exit(uintptr_t base, uint32_t csr) {
  pbl_writel(csr & ~RP2350_QMI_DIRECT_CSR_EN, base + RP2350_QMI_DIRECT_CSR_OFFSET);
  pbl_mb();
  prv_isb();
}

static PBL_ALWAYS_INLINE void prv_tx_push(uintptr_t base, uint32_t word) {
  while ((pbl_readl(base + RP2350_QMI_DIRECT_CSR_OFFSET) & RP2350_QMI_DIRECT_CSR_TXFULL) != 0U) {
  }
  pbl_writel(word, base + RP2350_QMI_DIRECT_TX_OFFSET);
}

static PBL_ALWAYS_INLINE void prv_xfer(uintptr_t base, uint32_t csr, uint32_t deselect_cyc,
                                       const struct qmi_op *cmd, const uint8_t *tx, uint8_t *rx,
                                       size_t len) {
  pbl_writel(csr | RP2350_QMI_DIRECT_CSR_ASSERT_CS0N, base + RP2350_QMI_DIRECT_CSR_OFFSET);

  prv_tx_push(base, RP2350_QMI_DIRECT_TX_NOPUSH | RP2350_QMI_DIRECT_TX_OE |
                        PBL_FIELD_PREP(RP2350_QMI_DIRECT_TX_IWIDTH_MASK, cmd->cmd_iwidth) |
                        cmd->opcode);

  for (uint8_t i = cmd->addr_nbytes; i > 0U; i--) {
    const uint8_t byte = (uint8_t)(cmd->addr >> ((i - 1U) * 8U));

    prv_tx_push(base, RP2350_QMI_DIRECT_TX_NOPUSH | RP2350_QMI_DIRECT_TX_OE |
                          PBL_FIELD_PREP(RP2350_QMI_DIRECT_TX_IWIDTH_MASK, cmd->addr_iwidth) |
                          byte);
  }

  for (uint8_t i = 0U; i < cmd->dummy_nbytes; i++) {
    // Drive 0xFF for the first post-address dummy byte so the memory never latches
    // a continuous-read mode pattern on dual/quad transfers.
    const bool mode_byte = i == 0U && cmd->addr_nbytes != 0U;
    const uint32_t oe = mode_byte ? (RP2350_QMI_DIRECT_TX_OE | 0xFFU) : 0U;

    prv_tx_push(base, RP2350_QMI_DIRECT_TX_NOPUSH | oe |
                          PBL_FIELD_PREP(RP2350_QMI_DIRECT_TX_IWIDTH_MASK, cmd->dummy_iwidth));
  }

  if (tx != nullptr) {
    const uint32_t tx_flags = RP2350_QMI_DIRECT_TX_NOPUSH | RP2350_QMI_DIRECT_TX_OE |
                              PBL_FIELD_PREP(RP2350_QMI_DIRECT_TX_IWIDTH_MASK, cmd->data_iwidth);

    for (size_t i = 0U; i < len; i++) {
      prv_tx_push(base, tx_flags | tx[i]);
    }
  } else if (rx != nullptr) {
    const uint32_t rx_txword = PBL_FIELD_PREP(RP2350_QMI_DIRECT_TX_IWIDTH_MASK, cmd->data_iwidth);
    size_t tx_rem = len;
    size_t rx_rem = len;

    while (tx_rem > 0U || rx_rem > 0U) {
      const uint32_t status = pbl_readl(base + RP2350_QMI_DIRECT_CSR_OFFSET);

      if (tx_rem > 0U && (status & RP2350_QMI_DIRECT_CSR_TXFULL) == 0U) {
        pbl_writel(rx_txword, base + RP2350_QMI_DIRECT_TX_OFFSET);
        tx_rem--;
      }
      if (rx_rem > 0U && (status & RP2350_QMI_DIRECT_CSR_RXEMPTY) == 0U) {
        *rx++ = (uint8_t)pbl_readl(base + RP2350_QMI_DIRECT_RX_OFFSET);
        rx_rem--;
      }
    }
  }

  while ((pbl_readl(base + RP2350_QMI_DIRECT_CSR_OFFSET) & RP2350_QMI_DIRECT_CSR_BUSY) != 0U) {
  }

  pbl_writel(csr, base + RP2350_QMI_DIRECT_CSR_OFFSET);
  prv_delay_cycles(deselect_cyc);
}

static PBL_ALWAYS_INLINE void prv_cache_invalidate_lines(uintptr_t maint_base, uint32_t start,
                                                         uint32_t end) {
  for (uint32_t offs = start; offs < end; offs += RP2350_XIP_CACHE_LINE_SIZE) {
    pbl_writeb(0U, maint_base + offs + RP2350_XIP_CACHE_OP_INVALIDATE_ADDR);
  }
  pbl_mb();
  prv_isb();
}

static PBL_SECTION_RAM void prv_ram_exec(uintptr_t base, uint32_t csr, uint32_t deselect_cyc,
                                         const struct qmi_op *cmd, const uint8_t *tx, uint8_t *rx,
                                         size_t len) {
  const unsigned int key = pbl_irq_disable_all();

  prv_direct_enter(base, csr);
  prv_xfer(base, csr, deselect_cyc, cmd, tx, rx, len);
  prv_direct_exit(base, csr);

  pbl_irq_restore_all(key);
}

static PBL_SECTION_RAM void prv_ram_poll(uintptr_t base, uint32_t csr, uint32_t deselect_cyc,
                                         const struct qmi_op *cmd, const uint8_t *tx, size_t len,
                                         const struct qmi_op *status, uint8_t mask, uint8_t match) {
  const unsigned int key = pbl_irq_disable_all();
  uint8_t sr;

  prv_direct_enter(base, csr);
  prv_xfer(base, csr, deselect_cyc, cmd, tx, nullptr, len);
  do {
    prv_xfer(base, csr, deselect_cyc, status, nullptr, &sr, 1U);
  } while ((sr & mask) != match);
  prv_direct_exit(base, csr);

  pbl_irq_restore_all(key);
}

static PBL_SECTION_RAM void prv_ram_poll_suspend(uintptr_t base, uint32_t csr,
                                                 uint32_t deselect_cyc, const struct qmi_op *cmd,
                                                 const struct qmi_op *status, uint8_t mask,
                                                 uint8_t match, const struct qmi_op *suspend,
                                                 const struct qmi_op *resume, uint32_t suspend_cyc,
                                                 uint32_t resume_cyc) {
  const unsigned int key = pbl_irq_disable_all();
  uint32_t resumed;
  uint8_t sr;

  prv_direct_enter(base, csr);
  prv_xfer(base, csr, deselect_cyc, cmd, nullptr, nullptr, 0U);
  resumed = pbl_cycle_get_32();

  while (true) {
    prv_xfer(base, csr, deselect_cyc, status, nullptr, &sr, 1U);
    if ((sr & mask) == match) {
      break;
    }

    if ((pbl_cycle_get_32() - resumed) < resume_cyc || !pbl_irq_window_pending(key)) {
      continue;
    }

    prv_xfer(base, csr, deselect_cyc, suspend, nullptr, nullptr, 0U);
    prv_delay_cycles(suspend_cyc);
    do {
      prv_xfer(base, csr, deselect_cyc, status, nullptr, &sr, 1U);
    } while ((sr & mask) != match);

    // Leave direct mode so handlers summoned by pbl_irq_window() can fetch from XIP flash
    prv_direct_exit(base, csr);
    pbl_irq_window();
    prv_direct_enter(base, csr);

    prv_xfer(base, csr, deselect_cyc, resume, nullptr, nullptr, 0U);
    resumed = pbl_cycle_get_32();
  }

  prv_direct_exit(base, csr);
  pbl_irq_restore_all(key);
}

static PBL_ALWAYS_INLINE void prv_read_check_words(uintptr_t mem_base, uintptr_t maint_base,
                                                   uint32_t *words) {
  prv_cache_invalidate_lines(maint_base, 0U, CHECK_WORDS * sizeof(uint32_t));
  for (size_t i = 0U; i < CHECK_WORDS; i++) {
    words[i] = *(const volatile uint32_t *)(mem_base + (i * sizeof(uint32_t)));
  }
}

static PBL_SECTION_RAM int prv_ram_set_read(uintptr_t base, uint32_t csr, uintptr_t mem_base,
                                            uintptr_t maint_base, uint32_t rfmt, uint32_t rcmd,
                                            uint32_t timing) {
  const unsigned int key = pbl_irq_disable_all();
  uint32_t before[CHECK_WORDS];
  uint32_t after[CHECK_WORDS];
  uint32_t old_rfmt;
  uint32_t old_rcmd;
  uint32_t old_timing;
  int ret = 0;

  prv_read_check_words(mem_base, maint_base, before);
  old_rfmt = pbl_readl(base + RP2350_QMI_M0_RFMT_OFFSET);
  old_rcmd = pbl_readl(base + RP2350_QMI_M0_RCMD_OFFSET);
  old_timing = pbl_readl(base + RP2350_QMI_M0_TIMING_OFFSET);

  prv_direct_enter(base, csr);
  pbl_writel(rfmt, base + RP2350_QMI_M0_RFMT_OFFSET);
  pbl_writel(rcmd, base + RP2350_QMI_M0_RCMD_OFFSET);
  pbl_writel(timing, base + RP2350_QMI_M0_TIMING_OFFSET);
  prv_direct_exit(base, csr);

  prv_read_check_words(mem_base, maint_base, after);
  for (size_t i = 0U; i < CHECK_WORDS; i++) {
    if (before[i] != after[i]) {
      ret = -EIO;
    }
  }

  if (ret != 0) {
    prv_direct_enter(base, csr);
    pbl_writel(old_rfmt, base + RP2350_QMI_M0_RFMT_OFFSET);
    pbl_writel(old_rcmd, base + RP2350_QMI_M0_RCMD_OFFSET);
    pbl_writel(old_timing, base + RP2350_QMI_M0_TIMING_OFFSET);
    prv_direct_exit(base, csr);
    prv_read_check_words(mem_base, maint_base, after);
  }

  pbl_irq_restore_all(key);

  return ret;
}

static PBL_SECTION_RAM void prv_power_down(const struct pbl_spi_mem *mem,
                                           const struct pbl_spi_mem_pm *pm, pbl_spi_mem_pm_fn_t fn,
                                           void *arg) {
  const struct pbl_spi_mem_rp2350_qmi *qmi = prv_qmi(mem);
  const uintptr_t base = qmi->base;
  const uint32_t csr = qmi->data->direct_csr;
  const uint32_t deselect_cyc = qmi->data->deselect_cyc;
  const uint32_t cycles_per_us = PBL_DIV_ROUND_UP(pbl_cycles_per_sec(), PBL_USEC_PER_SEC);
  struct qmi_op enter = {};
  struct qmi_op exit = {};
  uint32_t enter_cyc = 0U;
  uint32_t exit_cyc = 0U;
  const bool cmds = pm != nullptr;

  if (cmds) {
    enter = prv_encode(&pm->enter);
    exit = prv_encode(&pm->exit);
    enter_cyc = pm->enter_us * cycles_per_us;
    exit_cyc = pm->exit_us * cycles_per_us;
  }

  pbl_mb();

  if (cmds) {
    prv_direct_enter(base, csr);
    prv_xfer(base, csr, deselect_cyc, &enter, nullptr, nullptr, 0U);
    prv_direct_exit(base, csr);
    prv_delay_cycles(enter_cyc);
  }

  fn(arg);

  if (cmds) {
    prv_direct_enter(base, csr);
    prv_xfer(base, csr, deselect_cyc, &exit, nullptr, nullptr, 0U);
    prv_direct_exit(base, csr);
    prv_delay_cycles(exit_cyc);
  }
}

static void prv_update_direct_timing(const struct pbl_spi_mem_rp2350_qmi *qmi, uint64_t rate_mhz) {
  const uint32_t clk_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  const uint32_t div =
      PBL_CLAMP(PBL_DIV_ROUND_UP(clk_hz, DIRECT_TARGET_HZ), DIRECT_MIN_DIV, DIRECT_MAX_DIV);

  qmi->data->direct_csr =
      RP2350_QMI_DIRECT_CSR_EN | PBL_FIELD_PREP(RP2350_QMI_DIRECT_CSR_CLKDIV_MASK, div);
  qmi->data->deselect_cyc =
      (uint32_t)PBL_DIV_ROUND_UP((uint64_t)clk_hz * DESELECT_NS, PBL_NSEC_PER_SEC);
}

static uint32_t prv_compute_m0_timing(uint32_t base_timing, uint32_t clk_hz, uint32_t max_hz) {
  const uint32_t clkdiv = PBL_CLAMP(PBL_DIV_ROUND_UP(clk_hz, max_hz), M0_MIN_DIV, M0_MAX_DIV);
  const uint32_t rxdelay = (clkdiv <= 2U) ? 2U : 1U;
  uint32_t timing = base_timing;

  timing &= ~(RP2350_QMI_M0_TIMING_CLKDIV_MASK | RP2350_QMI_M0_TIMING_RXDELAY_MASK);
  timing |= PBL_FIELD_PREP(RP2350_QMI_M0_TIMING_CLKDIV_MASK, clkdiv) |
            PBL_FIELD_PREP(RP2350_QMI_M0_TIMING_RXDELAY_MASK, rxdelay);
  if (PBL_FIELD_GET(RP2350_QMI_M0_TIMING_COOLDOWN_MASK, timing) == 0U) {
    timing |= PBL_FIELD_PREP(RP2350_QMI_M0_TIMING_COOLDOWN_MASK, 1U);
  }

  return timing;
}

static void prv_clk_rate_changed(struct pbl_clk_notifier *nb, uint64_t rate_mhz) {
  struct pbl_spi_mem_rp2350_qmi_data *data =
      PBL_CONTAINER_OF(nb, struct pbl_spi_mem_rp2350_qmi_data, clk_nb);
  const struct pbl_spi_mem_rp2350_qmi *qmi = data->qmi;

  if (rate_mhz == 0ULL) {
    return;
  }

  prv_update_direct_timing(qmi, rate_mhz);

  if (data->dirmap_ready && qmi->max_hz != 0U) {
    const uint32_t clk_hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
    const uint32_t timing = prv_compute_m0_timing(data->m0_timing, clk_hz, qmi->max_hz);

    if (timing != data->m0_timing &&
        prv_ram_set_read(qmi->base, data->direct_csr, qmi->mem_base, qmi->maint_base, data->m0_rfmt,
                         data->m0_rcmd, timing) == 0) {
      data->m0_timing = timing;
    }
  }
}

static int prv_start(const struct pbl_spi_mem *mem) {
  const struct pbl_spi_mem_rp2350_qmi *qmi = prv_qmi(mem);
  uint64_t rate_mhz;
  int ret;

  if (qmi->data->started) {
    return 0;
  }

  ret = pbl_clk_enable(&qmi->clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&qmi->clk, &rate_mhz);
  if (ret != 0) {
    (void)pbl_clk_disable(&qmi->clk);
    return ret;
  }

  prv_update_direct_timing(qmi, rate_mhz);
  qmi->data->qmi = qmi;
  qmi->data->clk_nb = (struct pbl_clk_notifier){
    .clk = qmi->clk,
    .fn = prv_clk_rate_changed,
  };
  qmi->data->started = true;
  pbl_clk_notifier_register(&qmi->data->clk_nb);

  return 0;
}

static int prv_exec_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  const struct pbl_spi_mem_rp2350_qmi *qmi = prv_qmi(mem);
  const struct qmi_op cmd = prv_encode(op);
  const uint8_t *tx = nullptr;
  uint8_t *rx = nullptr;
  size_t len = 0U;
  int ret;

  ret = prv_start(mem);
  if (ret != 0) {
    return ret;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    len = op->data.nbytes;
    if (len > sizeof(s_bounce)) {
      return -EINVAL;
    }
    memcpy(s_bounce, op->data.buf.out, len);
    tx = s_bounce;
  } else if (op->data.dir == PBL_SPI_MEM_DATA_IN) {
    len = op->data.nbytes;
    rx = op->data.buf.in;
  }

  prv_ram_exec(qmi->base, qmi->data->direct_csr, qmi->data->deselect_cyc, &cmd, tx, rx, len);

  return 0;
}

static int prv_poll_status(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op,
                           const struct pbl_spi_mem_op *status, uint8_t mask, uint8_t match,
                           const struct pbl_spi_mem_suspend *susp) {
  const struct pbl_spi_mem_rp2350_qmi *qmi = prv_qmi(mem);
  const struct qmi_op cmd = prv_encode(op);
  const struct qmi_op st = prv_encode(status);
  const uint8_t *tx = nullptr;
  size_t len = 0U;
  int ret;

  ret = prv_start(mem);
  if (ret != 0) {
    return ret;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_IN) {
    return -ENOTSUP;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    len = op->data.nbytes;
    if (len > sizeof(s_bounce)) {
      return -EINVAL;
    }
    memcpy(s_bounce, op->data.buf.out, len);
    tx = s_bounce;
  }

  if (tx == nullptr && susp != nullptr && susp->suspend.data.dir == PBL_SPI_MEM_NO_DATA &&
      susp->resume.data.dir == PBL_SPI_MEM_NO_DATA) {
    const uint32_t cycles_per_us = PBL_DIV_ROUND_UP(pbl_cycles_per_sec(), PBL_USEC_PER_SEC);
    const struct qmi_op suspend = prv_encode(&susp->suspend);
    const struct qmi_op resume = prv_encode(&susp->resume);

    prv_ram_poll_suspend(qmi->base, qmi->data->direct_csr, qmi->data->deselect_cyc, &cmd, &st, mask,
                         match, &suspend, &resume, susp->suspend_us * cycles_per_us,
                         susp->resume_us * cycles_per_us);
    return 0;
  }

  prv_ram_poll(qmi->base, qmi->data->direct_csr, qmi->data->deselect_cyc, &cmd, tx, len, &st, mask,
               match);

  return 0;
}

static int prv_dirmap_create(const struct pbl_spi_mem *mem, struct pbl_spi_mem_dirmap *desc) {
  const struct pbl_spi_mem_rp2350_qmi *qmi = prv_qmi(mem);
  const struct pbl_spi_mem_op *op = &desc->op;
  uint32_t suffix_len = 0U;
  uint32_t suffix_val = 0U;
  uint32_t dummy_width = 0U;
  uint32_t dummy_bits = (uint32_t)op->dummy.nbytes * 8U;
  uint32_t rfmt;
  uint32_t rcmd;
  uint32_t boot_timing;
  uint32_t timing;
  int ret;

  ret = prv_start(mem);
  if (ret != 0) {
    return ret;
  }

  if (desc->offset >= qmi->mem_size || op->addr.nbytes != 3U) {
    return -ENOTSUP;
  }

  if (op->dummy.nbytes != 0U) {
    dummy_width = prv_width(op->dummy.buswidth);
    if (op->addr.buswidth > 1U) {
      suffix_len = RP2350_QMI_M0_RFMT_SUFFIX_LEN_8;
      suffix_val = 0xFFU;
      dummy_bits -= 8U;
    }
  }

  if (dummy_bits > RP2350_QMI_M0_RFMT_DUMMY_MAX_BITS || (dummy_bits % 4U) != 0U) {
    return -ENOTSUP;
  }

  rfmt = RP2350_QMI_M0_RFMT_PREFIX_LEN |
         PBL_FIELD_PREP(RP2350_QMI_M0_RFMT_PREFIX_WIDTH_MASK, prv_width(op->cmd.buswidth)) |
         PBL_FIELD_PREP(RP2350_QMI_M0_RFMT_ADDR_WIDTH_MASK, prv_width(op->addr.buswidth)) |
         PBL_FIELD_PREP(RP2350_QMI_M0_RFMT_SUFFIX_WIDTH_MASK, dummy_width) |
         PBL_FIELD_PREP(RP2350_QMI_M0_RFMT_DUMMY_WIDTH_MASK, dummy_width) |
         PBL_FIELD_PREP(RP2350_QMI_M0_RFMT_DATA_WIDTH_MASK, prv_width(op->data.buswidth)) |
         PBL_FIELD_PREP(RP2350_QMI_M0_RFMT_SUFFIX_LEN_MASK, suffix_len) |
         PBL_FIELD_PREP(RP2350_QMI_M0_RFMT_DUMMY_LEN_MASK, dummy_bits / 4U);
  rcmd = PBL_FIELD_PREP(RP2350_QMI_M0_RCMD_PREFIX_MASK, op->cmd.opcode) |
         PBL_FIELD_PREP(RP2350_QMI_M0_RCMD_SUFFIX_MASK, suffix_val);

  boot_timing = pbl_readl(qmi->base + RP2350_QMI_M0_TIMING_OFFSET);
  timing = boot_timing;
  if (qmi->max_hz != 0U) {
    uint64_t rate_mhz;

    ret = pbl_clk_get_rate(&qmi->clk, &rate_mhz);
    if (ret != 0) {
      return ret;
    }

    timing =
        prv_compute_m0_timing(boot_timing, (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ), qmi->max_hz);
  }

  ret = prv_ram_set_read(qmi->base, qmi->data->direct_csr, qmi->mem_base, qmi->maint_base, rfmt,
                         rcmd, timing);
  if (ret != 0 && timing != boot_timing) {
    timing = boot_timing;
    ret = prv_ram_set_read(qmi->base, qmi->data->direct_csr, qmi->mem_base, qmi->maint_base, rfmt,
                           rcmd, timing);
  }
  if (ret != 0) {
    return ret;
  }

  qmi->data->m0_rfmt = rfmt;
  qmi->data->m0_rcmd = rcmd;
  qmi->data->m0_timing = timing;
  qmi->data->dirmap_ready = true;

  desc->length = PBL_MIN(desc->length, qmi->mem_size - desc->offset);
  desc->ptr = (const void *)(qmi->mem_base + desc->offset);

  return 0;
}

static int prv_dirmap_read(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_dirmap *desc,
                           uint32_t offs, void *buf, size_t len) {
  memcpy(buf, (const void *)(prv_qmi(mem)->mem_base + offs), len);

  return 0;
}

static void prv_dirmap_invalidate(const struct pbl_spi_mem *mem,
                                  const struct pbl_spi_mem_dirmap *desc, uint32_t offs,
                                  size_t len) {
  const struct pbl_spi_mem_rp2350_qmi *qmi = prv_qmi(mem);
  uint32_t start;
  uint32_t end;

  if (len == 0U || offs >= desc->offset + desc->length) {
    return;
  }

  len = PBL_MIN(len, desc->offset + desc->length - offs);
  start = offs & ~(uint32_t)(RP2350_XIP_CACHE_LINE_SIZE - 1U);
  end = (offs + (uint32_t)len + RP2350_XIP_CACHE_LINE_SIZE - 1U) &
        ~(uint32_t)(RP2350_XIP_CACHE_LINE_SIZE - 1U);

  if ((end - start) >= RP2350_XIP_CACHE_SIZE) {
    const uintptr_t set_way_base =
        qmi->maint_base + RP2350_XIP_CACHE_ADDR_SPACE_SIZE - RP2350_XIP_CACHE_SIZE;

    for (uint32_t line = 0U; line < RP2350_XIP_CACHE_SIZE; line += RP2350_XIP_CACHE_LINE_SIZE) {
      pbl_writeb(0U, set_way_base + line + RP2350_XIP_CACHE_OP_INVALIDATE_SET_WAY);
    }
    pbl_mb();
    prv_isb();
    return;
  }

  prv_cache_invalidate_lines(qmi->maint_base, start, end);
}

static int prv_init(const struct pbl_spi_mem *mem) {
  if (!pbl_spi_mem_is_xip(mem)) {
    return 0;
  }

  return prv_start(mem);
}

const struct pbl_spi_mem_ops pbl_spi_mem_rp2350_qmi_ops = {
  .init = prv_init,
  .supports_op = prv_supports_op,
  .adjust_op_size = prv_adjust_op_size,
  .exec_op = prv_exec_op,
  .poll_status = prv_poll_status,
  .dirmap_create = prv_dirmap_create,
  .dirmap_read = prv_dirmap_read,
  .dirmap_invalidate = prv_dirmap_invalidate,
  .power_down = prv_power_down,
};

#include PBL_DT_INSTANCES(raspberrypi_rp2350_qmi)
