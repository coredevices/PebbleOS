/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/spi/mem/sf32lb_mpi.h>
#include <pbl/kernel/barrier.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/section.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/sf32lb52_mpi.h>

#ifdef CONFIG_SOC_SF32LB57
#include <hardware/sf32lb57_mpi.h>

#define CIR_OFFSET  SF32LB57_MPI_CIR_OFFSET
#define TIMR_OFFSET SF32LB57_MPI_TIMR_OFFSET
#else
#define CIR_OFFSET  SF32LB52_MPI_CIR_OFFSET
#define TIMR_OFFSET SF32LB52_MPI_TIMR_OFFSET
#endif

#define FIFO_SIZE      64U
#define WORD_SIZE      sizeof(uint32_t)
#define MAX_DCYC       31U
#define MAX_ADDR_BYTES 4U
#define ALT_BYTE       0xFFU
// Interval between the status reads of the second command slot
#define CMD_INTERVAL 0x50005000U
// Controller timeout, as previous flash drivers always set it
#define TIMEOUT 0xFFU

// Divider that keeps the bus slow enough for any memory on any of the clocks of the controller
#define DIV_SLOW 8U

// Wait after the controller is enabled again with a new divider
#define DIV_SETTLE_US 20U
// Window words compared before and after changing the read command
#define CHECK_WORDS 4U

// Write data is staged here: the source may be the memory being programmed
static uint8_t PBL_ALIGNED(32) s_bounce[256];

struct ccr_op {
  uint32_t ccr;
  uint32_t addr;
  uint8_t opcode;
};

static const struct pbl_spi_mem_sf32lb_mpi *prv_mpi(const struct pbl_spi_mem *mem) {
  return PBL_CONTAINER_OF(mem, const struct pbl_spi_mem_sf32lb_mpi, mem);
}

static uintptr_t prv_base(const struct pbl_spi_mem_sf32lb_mpi *mpi) {
  return mpi->mpi->base;
}

static uintptr_t prv_mem_base(const struct pbl_spi_mem_sf32lb_mpi *mpi) {
  return mpi->mpi->mem_base;
}

static PBL_ALWAYS_INLINE uint32_t prv_mode(uint8_t buswidth) {
  switch (buswidth) {
    case 0U:
      return MPI_CCR_MODE_NONE;
    case 1U:
      return MPI_CCR_MODE_SINGLE;
    case 2U:
      return MPI_CCR_MODE_DUAL;
    default:
      return MPI_CCR_MODE_QUAD;
  }
}

static bool prv_width_ok(uint8_t buswidth) {
  return buswidth == 0U || buswidth == 1U || buswidth == 2U || buswidth == 4U;
}

static PBL_ALWAYS_INLINE uint32_t prv_dummy_cycles(const struct pbl_spi_mem_op *op) {
  return (op->dummy.buswidth != 0U) ? (op->dummy.nbytes * 8U) / op->dummy.buswidth : 0U;
}

// The first dummy byte after an address goes out as an 0xFF alternate byte, so that the memory
// never sees a continuous read mode pattern
static PBL_ALWAYS_INLINE uint32_t prv_alt_cycles(const struct pbl_spi_mem_op *op) {
  uint32_t cycles;

  if (op->addr.nbytes == 0U) {
    return 0U;
  }

  cycles = 8U / op->addr.buswidth;

  return (prv_dummy_cycles(op) >= cycles) ? cycles : 0U;
}

static PBL_ALWAYS_INLINE struct ccr_op prv_encode(const struct pbl_spi_mem_op *op) {
  uint32_t alt = prv_alt_cycles(op);
  uint32_t ccr = PBL_FIELD_PREP(MPI_CCR_IMODE_MASK, prv_mode(op->cmd.buswidth));

  if (op->addr.nbytes != 0U) {
    ccr |= PBL_FIELD_PREP(MPI_CCR_ADMODE_MASK, prv_mode(op->addr.buswidth)) |
           PBL_FIELD_PREP(MPI_CCR_ADSIZE_MASK, op->addr.nbytes - 1U);
  }

  if (alt != 0U) {
    ccr |= PBL_FIELD_PREP(MPI_CCR_ABMODE_MASK, prv_mode(op->addr.buswidth)) |
           PBL_FIELD_PREP(MPI_CCR_ABSIZE_MASK, 0U);
  }

  ccr |= PBL_FIELD_PREP(MPI_CCR_DCYC_MASK, prv_dummy_cycles(op) - alt);

  if (op->data.dir != PBL_SPI_MEM_NO_DATA) {
    ccr |= PBL_FIELD_PREP(MPI_CCR_DMODE_MASK, prv_mode(op->data.buswidth));
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    ccr |= MPI_CCR_FMODE_WRITE;
  }

  return (struct ccr_op){.ccr = ccr, .addr = op->addr.val, .opcode = op->cmd.opcode};
}

static bool prv_supports_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  if (op->cmd.buswidth != 1U || !prv_width_ok(op->addr.buswidth) ||
      !prv_width_ok(op->dummy.buswidth) || !prv_width_ok(op->data.buswidth)) {
    return false;
  }

  if (op->addr.nbytes > MAX_ADDR_BYTES || (op->addr.nbytes != 0U && op->addr.buswidth == 0U)) {
    return false;
  }

  if (prv_dummy_cycles(op) - prv_alt_cycles(op) > MAX_DCYC) {
    return false;
  }

  // Reads are split into FIFO-sized pieces by advancing the address
  return op->data.dir != PBL_SPI_MEM_DATA_IN || op->addr.nbytes != 0U ||
         op->data.nbytes <= FIFO_SIZE;
}

static int prv_adjust_op_size(const struct pbl_spi_mem *mem, struct pbl_spi_mem_op *op) {
  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    op->data.nbytes = PBL_MIN(op->data.nbytes, sizeof(s_bounce));
  }

  return 0;
}

// Everything from here to the end of the section runs with interrupts disabled, from RAM, and
// calls nothing: with the CPU executing from the memory, it may be unreadable meanwhile.

static PBL_ALWAYS_INLINE void prv_wait_flag(uintptr_t base, uint32_t flag) {
  while ((pbl_readl(base + SF32LB52_MPI_SR_OFFSET) & flag) == 0U) {
  }
}

static PBL_ALWAYS_INLINE void prv_issue(uintptr_t base, const struct ccr_op *cmd) {
  pbl_writel(cmd->ccr, base + SF32LB52_MPI_CCR1_OFFSET);
  pbl_writel(cmd->addr, base + SF32LB52_MPI_AR1_OFFSET);
  pbl_writel(cmd->opcode, base + SF32LB52_MPI_CMDR1_OFFSET);
  prv_wait_flag(base, MPI_SR_TCF);
  pbl_writel(MPI_SCR_TCFC, base + SF32LB52_MPI_SCR_OFFSET);
}

static PBL_ALWAYS_INLINE void prv_pop(uintptr_t base, uint8_t *buf, size_t len) {
  for (size_t i = 0U; i < len; i += WORD_SIZE) {
    uint32_t word = pbl_readl(base + SF32LB52_MPI_DR_OFFSET);

    for (size_t j = 0U; j < WORD_SIZE && (i + j) < len; j++) {
      buf[i + j] = (uint8_t)(word >> (8U * j));
    }
  }
}

static PBL_ALWAYS_INLINE void prv_delay_cycles(uint32_t cycles) {
  const uint32_t start = pbl_cycle_get_32();

  while ((pbl_cycle_get_32() - start) < cycles) {
  }
}

static PBL_ALWAYS_INLINE uint8_t prv_read_status(uintptr_t base, const struct ccr_op *status) {
  uint8_t val;

  pbl_writel(0U, base + SF32LB52_MPI_DLR1_OFFSET);
  prv_issue(base, status);
  prv_pop(base, &val, 1U);

  return val;
}

static PBL_SECTION_RAM void prv_ram_read(uintptr_t base, const struct ccr_op *cmd, uint8_t *buf,
                                         size_t len) {
  const unsigned int key = pbl_irq_disable_all();

  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, len - 1U), base + SF32LB52_MPI_DLR1_OFFSET);
  prv_issue(base, cmd);
  prv_pop(base, buf, len);

  pbl_irq_restore_all(key);
}

// Issues the command, then pushes its data byte by byte as the FIFO has room, and with status
// polls the status until it matches
static PBL_SECTION_RAM void prv_ram_write(uintptr_t base, const struct ccr_op *cmd, size_t len,
                                          const struct ccr_op *status, uint8_t mask,
                                          uint8_t match) {
  const unsigned int key = pbl_irq_disable_all();

  pbl_writel(PBL_FIELD_PREP(MPI_DLR_DLEN_MASK, len - 1U), base + SF32LB52_MPI_DLR1_OFFSET);
  pbl_writel(cmd->ccr, base + SF32LB52_MPI_CCR1_OFFSET);
  pbl_writel(cmd->addr, base + SF32LB52_MPI_AR1_OFFSET);
  pbl_writel(cmd->opcode, base + SF32LB52_MPI_CMDR1_OFFSET);

  for (size_t i = 0U; i < len; i++) {
    while ((pbl_readl(base + SF32LB52_MPI_FIFOCR_OFFSET) & MPI_FIFOCR_TXF) != 0U) {
    }
    pbl_writeb(s_bounce[i], base + SF32LB52_MPI_DR_OFFSET);
  }

  prv_wait_flag(base, MPI_SR_TCF);
  pbl_writel(MPI_SCR_TCFC, base + SF32LB52_MPI_SCR_OFFSET);

  if (status != nullptr) {
    while ((prv_read_status(base, status) & mask) != match) {
    }
  }

  pbl_irq_restore_all(key);
}

static PBL_SECTION_RAM void prv_ram_cmd(uintptr_t base, const struct ccr_op *cmd) {
  const unsigned int key = pbl_irq_disable_all();

  prv_issue(base, cmd);

  pbl_irq_restore_all(key);
}

// Issues the command, set up beforehand, then polls the status until it matches
static PBL_SECTION_RAM void prv_ram_poll(uintptr_t base, const struct ccr_op *cmd,
                                         const struct ccr_op *status, uint8_t mask, uint8_t match) {
  const unsigned int key = pbl_irq_disable_all();

  prv_issue(base, cmd);
  while ((prv_read_status(base, status) & mask) != match) {
  }

  pbl_irq_restore_all(key);
}

static PBL_ALWAYS_INLINE void prv_read_window(uintptr_t mem_base, uint32_t *words) {
  pbl_dcache_invalidate_range((void *)mem_base, CHECK_WORDS * WORD_SIZE);

  for (size_t i = 0U; i < CHECK_WORDS; i++) {
    words[i] = *(const volatile uint32_t *)(mem_base + (i * WORD_SIZE));
  }
}

// Polls the status in software, and whenever an interrupt is pending suspends the operation,
// lets the interrupts more urgent than the kernel's own run, and resumes it; never sooner than
// resume_cyc after the last resume, so that the operation progresses
static PBL_SECTION_RAM void prv_ram_poll_suspend(uintptr_t base, const struct ccr_op *cmd,
                                                 const struct ccr_op *status, uint8_t mask,
                                                 uint8_t match, const struct ccr_op *suspend,
                                                 const struct ccr_op *resume, uint32_t suspend_cyc,
                                                 uint32_t resume_cyc) {
  const unsigned int key = pbl_irq_disable_all();
  uint32_t resumed;

  prv_issue(base, cmd);
  resumed = pbl_cycle_get_32();

  while ((prv_read_status(base, status) & mask) != match) {
    if ((pbl_cycle_get_32() - resumed) < resume_cyc || !pbl_irq_window_pending(key)) {
      continue;
    }

    prv_issue(base, suspend);
    prv_delay_cycles(suspend_cyc);
    while ((prv_read_status(base, status) & mask) != match) {
    }

    pbl_irq_window();

    prv_issue(base, resume);
    resumed = pbl_cycle_get_32();
    // The part may still report idle until it has resumed
    prv_delay_cycles(suspend_cyc);
  }

  pbl_irq_restore_all(key);
}

// Changes the window's read command and, with a divider, the bus clock, keeping the previous
// ones if the window reads differently
static PBL_SECTION_RAM int prv_ram_set_read(uintptr_t base, uintptr_t mem_base, uint8_t opcode,
                                            uint32_t ccr, uint32_t div, uint32_t settle) {
  const unsigned int key = pbl_irq_disable_all();
  uint32_t before[CHECK_WORDS];
  uint32_t after[CHECK_WORDS];
  uint32_t hcmdr = pbl_readl(base + SF32LB52_MPI_HCMDR_OFFSET);
  uint32_t hrccr = pbl_readl(base + SF32LB52_MPI_HRCCR_OFFSET);
  uint32_t hrabr = pbl_readl(base + SF32LB52_MPI_HRABR_OFFSET);
  uint32_t psclr = pbl_readl(base + SF32LB52_MPI_PSCLR_OFFSET);
  uint32_t cr = pbl_readl(base + SF32LB52_MPI_CR_OFFSET);
  int ret = 0;

  prv_read_window(mem_base, before);

  pbl_writel(ALT_BYTE, base + SF32LB52_MPI_HRABR_OFFSET);
  pbl_writel(ccr, base + SF32LB52_MPI_HRCCR_OFFSET);
  pbl_writel((hcmdr & ~MPI_HCMDR_RCMD_MASK) | PBL_FIELD_PREP(MPI_HCMDR_RCMD_MASK, opcode),
             base + SF32LB52_MPI_HCMDR_OFFSET);
  if (div != 0U) {
    // The controller only takes a divider while disabled
    pbl_writel(cr & ~MPI_CR_EN, base + SF32LB52_MPI_CR_OFFSET);
    pbl_writel(div, base + SF32LB52_MPI_PSCLR_OFFSET);
    pbl_writel(cr, base + SF32LB52_MPI_CR_OFFSET);
    prv_delay_cycles(settle);
    // The first read after the controller is back is not checked
    prv_read_window(mem_base, after);
  }

  prv_read_window(mem_base, after);

  for (size_t i = 0U; i < CHECK_WORDS; i++) {
    if (before[i] != after[i]) {
      ret = -EIO;
    }
  }

  if (ret != 0) {
    pbl_writel(cr & ~MPI_CR_EN, base + SF32LB52_MPI_CR_OFFSET);
    pbl_writel(psclr, base + SF32LB52_MPI_PSCLR_OFFSET);
    pbl_writel(cr, base + SF32LB52_MPI_CR_OFFSET);
    prv_delay_cycles(settle);
    pbl_writel(hrabr, base + SF32LB52_MPI_HRABR_OFFSET);
    pbl_writel(hrccr, base + SF32LB52_MPI_HRCCR_OFFSET);
    pbl_writel(hcmdr, base + SF32LB52_MPI_HCMDR_OFFSET);
    prv_read_window(mem_base, after);
  }

  pbl_irq_restore_all(key);

  return ret;
}

// Every value is computed before the memory goes down: only fn may run from it meanwhile
static PBL_SECTION_RAM void prv_power_down(const struct pbl_spi_mem *mem,
                                           const struct pbl_spi_mem_pm *pm, pbl_spi_mem_pm_fn_t fn,
                                           void *arg) {
  const uintptr_t base = prv_base(prv_mpi(mem));
  const uint32_t cycles_per_us = PBL_DIV_ROUND_UP(pbl_cycles_per_sec(), PBL_USEC_PER_SEC);
  struct ccr_op enter = {};
  struct ccr_op exit = {};
  uint32_t enter_cycles = 0U;
  uint32_t exit_cycles = 0U;
  bool cmds = pm != nullptr;

  if (cmds) {
    enter = prv_encode(&pm->enter);
    exit = prv_encode(&pm->exit);
    enter_cycles = pm->enter_us * cycles_per_us;
    exit_cycles = pm->exit_us * cycles_per_us;
  }

  pbl_mb();

  if (cmds) {
    prv_issue(base, &enter);
    prv_delay_cycles(enter_cycles);
  }

  fn(arg);

  if (cmds) {
    prv_issue(base, &exit);
    prv_delay_cycles(exit_cycles);
  }
}

// Sets the bus divider, which the controller only takes while disabled
static PBL_SECTION_RAM void prv_ram_set_div(uintptr_t base, uint32_t div, uint32_t settle) {
  const unsigned int key = pbl_irq_disable_all();
  const uint32_t cr = pbl_readl(base + SF32LB52_MPI_CR_OFFSET);

  pbl_writel(cr & ~MPI_CR_EN, base + SF32LB52_MPI_CR_OFFSET);
  pbl_writel(div, base + SF32LB52_MPI_PSCLR_OFFSET);
  pbl_writel(cr, base + SF32LB52_MPI_CR_OFFSET);
  // The memory is not readable right away
  prv_delay_cycles(settle);

  pbl_irq_restore_all(key);
}

// Computed before the memory goes down
static uint32_t prv_settle_cycles(void) {
  return (uint32_t)((uint64_t)pbl_cycles_per_sec() * DIV_SETTLE_US / 1000000U);
}

// Divider that takes a clock down to a bus clock or less
static uint32_t prv_div(uint64_t rate_mhz, uint64_t bus_mhz) {
  const uint64_t div = (rate_mhz + bus_mhz - 1U) / PBL_MAX(bus_mhz, 1U);

  return (uint32_t)PBL_MIN(PBL_MAX(div, 1U), MPI_PSCLR_DIV_MASK);
}

static bool prv_clock_late(const struct pbl_spi_mem *mem) {
  return pbl_spi_mem_is_xip(mem) && prv_mpi(mem)->max_hz != 0U;
}

// Divider for the highest clock of the memory
static int prv_fast_div(const struct pbl_spi_mem_sf32lb_mpi *mpi, uint8_t *div) {
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_get_rate(&mpi->mpi->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  *div = (uint8_t)prv_div(rate_mhz, (uint64_t)mpi->max_hz * 1000U);

  return 0;
}

// Brings the controller up in NOR mode, once. The clock is never released: with XIP it must stay
// on.
static int prv_start(const struct pbl_spi_mem *mem) {
  const struct pbl_spi_mem_sf32lb_mpi *mpi = prv_mpi(mem);
  const uintptr_t base = prv_base(mpi);
  int ret;

  if (mpi->data->started) {
    return 0;
  }

  // The clocks of a memory the firmware runs from that states its highest clock wait for its
  // read operation: it may not take a faster bus with the one it boots with
  if (!prv_clock_late(mem)) {
    ret = pbl_memc_sf32lb_mpi_prepare(mpi->mpi);
    if (ret != 0) {
      return ret;
    }
  }

  ret = pbl_clk_enable(&mpi->mpi->clk);
  if (ret != 0) {
    return ret;
  }

  if (mpi->max_hz != 0U && !prv_clock_late(mem)) {
    ret = prv_fast_div(mpi, &mpi->data->div);
    if (ret != 0) {
      return ret;
    }
  }

  if (!pbl_spi_mem_is_xip(mem)) {
#ifdef CONFIG_SOC_SF32LB57
    // Reads sample on the inverted clock, as the boot ROM sets the memory it boots from
    pbl_modifyl(0U, SF32LB57_MPI_MISCR_SCKINV, base + SF32LB52_MPI_MISCR_OFFSET);
#endif
    pbl_modifyl(MPI_CR_DFM, MPI_CR_EN, base + SF32LB52_MPI_CR_OFFSET);
  }

  pbl_writel(ALT_BYTE, base + SF32LB52_MPI_ABR1_OFFSET);
  pbl_writel(CMD_INTERVAL, base + CIR_OFFSET);
  pbl_writel(TIMEOUT, base + TIMR_OFFSET);

  pbl_modifyl(MPI_FIFOCR_TXSLOTS_MASK, PBL_FIELD_PREP(MPI_FIFOCR_TXSLOTS_MASK, 1U),
              base + SF32LB52_MPI_FIFOCR_OFFSET);

  mpi->data->started = true;

  return 0;
}

static int prv_write(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op,
                     const struct pbl_spi_mem_op *status, uint8_t mask, uint8_t match) {
  const uintptr_t base = prv_base(prv_mpi(mem));
  const struct ccr_op cmd = prv_encode(op);
  const size_t len = op->data.nbytes;

  if (len == 0U || len > sizeof(s_bounce)) {
    return -EINVAL;
  }

  memcpy(s_bounce, op->data.buf.out, len);

  if (status != nullptr) {
    const struct ccr_op st = prv_encode(status);

    prv_ram_write(base, &cmd, len, &st, mask, match);
  } else {
    prv_ram_write(base, &cmd, len, nullptr, 0U, 0U);
  }

  return 0;
}

static int prv_exec_op(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op) {
  const uintptr_t base = prv_base(prv_mpi(mem));
  struct ccr_op cmd = prv_encode(op);
  int ret;

  ret = prv_start(mem);
  if (ret != 0) {
    return ret;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_IN) {
    uint8_t *buf = op->data.buf.in;
    size_t len = op->data.nbytes;

    while (len > 0U) {
      size_t chunk = PBL_MIN(len, FIFO_SIZE);

      prv_ram_read(base, &cmd, buf, chunk);
      cmd.addr += chunk;
      buf += chunk;
      len -= chunk;
    }

    return 0;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    return prv_write(mem, op, nullptr, 0U, 0U);
  }

  prv_ram_cmd(base, &cmd);

  return 0;
}

static int prv_poll_status(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_op *op,
                           const struct pbl_spi_mem_op *status, uint8_t mask, uint8_t match,
                           const struct pbl_spi_mem_suspend *susp) {
  const uintptr_t base = prv_base(prv_mpi(mem));
  const struct ccr_op cmd = prv_encode(op);
  const struct ccr_op st = prv_encode(status);
  int ret;

  ret = prv_start(mem);
  if (ret != 0) {
    return ret;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_IN) {
    return -ENOTSUP;
  }

  if (op->data.dir == PBL_SPI_MEM_DATA_OUT) {
    return prv_write(mem, op, status, mask, match);
  }

  if (susp != nullptr && susp->suspend.data.dir == PBL_SPI_MEM_NO_DATA &&
      susp->resume.data.dir == PBL_SPI_MEM_NO_DATA) {
    const uint32_t cycles_per_us = PBL_DIV_ROUND_UP(pbl_cycles_per_sec(), PBL_USEC_PER_SEC);
    const struct ccr_op suspend = prv_encode(&susp->suspend);
    const struct ccr_op resume = prv_encode(&susp->resume);

    prv_ram_poll_suspend(base, &cmd, &st, mask, match, &suspend, &resume,
                         susp->suspend_us * cycles_per_us, susp->resume_us * cycles_per_us);
    return 0;
  }

  prv_ram_poll(base, &cmd, &st, mask, match);

  return 0;
}

static int prv_dirmap_create(const struct pbl_spi_mem *mem, struct pbl_spi_mem_dirmap *desc) {
  const struct pbl_spi_mem_sf32lb_mpi *mpi = prv_mpi(mem);
  const uintptr_t base = prv_base(mpi);
  struct ccr_op cmd = prv_encode(&desc->op);
  uint32_t div;
  int ret;

  ret = prv_start(mem);
  if (ret != 0) {
    return ret;
  }

  // The bus goes to the clock of the memory with the read operation it is good for
  div = mpi->data->div;

  if (desc->offset >= mpi->mpi->mem_size) {
    return -ENOTSUP;
  }

  desc->length = PBL_MIN(desc->length, mpi->mpi->mem_size - desc->offset);
  desc->ptr = (const void *)(prv_mem_base(mpi) + desc->offset);

  if (PBL_FIELD_GET(MPI_HCMDR_RCMD_MASK, pbl_readl(base + SF32LB52_MPI_HCMDR_OFFSET)) ==
          cmd.opcode &&
      pbl_readl(base + SF32LB52_MPI_HRCCR_OFFSET) == cmd.ccr &&
      pbl_readl(base + SF32LB52_MPI_HRABR_OFFSET) == ALT_BYTE &&
      (div == 0U || (pbl_readl(base + SF32LB52_MPI_PSCLR_OFFSET) & MPI_PSCLR_DIV_MASK) == div)) {
    return 0;
  }

  if (!pbl_spi_mem_is_xip(mem)) {
    // The window has no read command yet: reading it before would stall the bus
    pbl_writel(ALT_BYTE, base + SF32LB52_MPI_HRABR_OFFSET);
    pbl_writel(cmd.ccr, base + SF32LB52_MPI_HRCCR_OFFSET);
    pbl_modifyl(MPI_HCMDR_RCMD_MASK, PBL_FIELD_PREP(MPI_HCMDR_RCMD_MASK, cmd.opcode),
                base + SF32LB52_MPI_HCMDR_OFFSET);
    if (div != 0U) {
      prv_ram_set_div(base, div, prv_settle_cycles());
    }
    return 0;
  }

  if (mpi->max_hz != 0U && !mpi->data->clocked) {
    // The read operation first, on a bus slow enough for any of the clocks of the controller,
    // then its clocks, and then the divider for the clock they leave
    ret = prv_ram_set_read(base, prv_mem_base(mpi), cmd.opcode, cmd.ccr, DIV_SLOW,
                           prv_settle_cycles());
    if (ret != 0) {
      return ret;
    }

    ret = pbl_memc_sf32lb_mpi_prepare(mpi->mpi);
    if (ret != 0) {
      return ret;
    }

    ret = prv_fast_div(mpi, &mpi->data->div);
    if (ret != 0) {
      return ret;
    }

    mpi->data->clocked = true;
    div = mpi->data->div;
  }

  // A memory that does not read the same on the faster bus stays on the slow one
  ret = prv_ram_set_read(base, prv_mem_base(mpi), cmd.opcode, cmd.ccr, div, prv_settle_cycles());
  if (ret != 0 && div != 0U) {
    ret = prv_ram_set_read(base, prv_mem_base(mpi), cmd.opcode, cmd.ccr, DIV_SLOW,
                           prv_settle_cycles());
  }

  return ret;
}

static int prv_dirmap_read(const struct pbl_spi_mem *mem, const struct pbl_spi_mem_dirmap *desc,
                           uint32_t offs, void *buf, size_t len) {
  memcpy(buf, (const void *)(prv_mem_base(prv_mpi(mem)) + offs), len);

  return 0;
}

static void prv_dirmap_invalidate(const struct pbl_spi_mem *mem,
                                  const struct pbl_spi_mem_dirmap *desc, uint32_t offs,
                                  size_t len) {
  uintptr_t addr;

  if (offs >= desc->offset + desc->length) {
    return;
  }

  len = PBL_MIN(len, desc->offset + desc->length - offs);
  addr = prv_mem_base(prv_mpi(mem)) + offs;
  pbl_dcache_invalidate_range((void *)addr, len);
  pbl_icache_invalidate_range((const void *)addr, len);
}

static int prv_init(const struct pbl_spi_mem *mem) {
  // A controller the firmware does not run from is brought up by its first use, so that its
  // clock stays off until then
  if (!pbl_spi_mem_is_xip(mem)) {
    return 0;
  }

  return prv_start(mem);
}

const struct pbl_spi_mem_ops pbl_spi_mem_sf32lb_mpi_ops = {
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

#include PBL_DT_INSTANCES(sifli_sf32lb52_mpi_spi_mem)
#include PBL_DT_INSTANCES(sifli_sf32lb57_mpi_spi_mem)
