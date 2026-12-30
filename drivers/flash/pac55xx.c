/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/flash/pac55xx.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/section.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/pac55xx_memctl.h>

#define ERASED_BYTE 0xFFU
#define LINE_SIZE   16U
#define LINE_WORDS  (LINE_SIZE / 4U)
#define PAGE_SIZE   PBL_KIB(1)
// Lines programmed with interrupts locked, about 30 us each
#define CHUNK_LINES 8U

// Programming and erasing need MCLK, which HCLK divides to, at 27 to 33 MHz
#define MCLK_HZ     30000000U
#define MCLK_MIN_HZ 27000000U
#define MCLK_MAX_HZ 33000000U
#define MCLKDIV_MAX 16U
// After a line programs, before the flash is read again
#define SETTLE_US 10U

struct prv_op {
  uintptr_t base;
  // MEMCTL with MCLK on the divided HCLK
  uint32_t memctl;
  // Iterations of a delay loop, at least a cycle each, for SETTLE_US
  uint32_t settle_loops;
};

static const struct pbl_flash_pac55xx *prv_pac(const struct pbl_flash *flash) {
  return PBL_CONTAINER_OF(flash, const struct pbl_flash_pac55xx, flash);
}

static PBL_SECTION_RAM void prv_ram_memctl(const struct prv_op *op, uint32_t memctl) {
  pbl_writel(MEMCTL_FLASHLOCK_MEMCTL, op->base + PAC55XX_MEMCTL_FLASHLOCK_OFFSET);
  pbl_writel(memctl, op->base + PAC55XX_MEMCTL_MEMCTL_OFFSET);
}

static PBL_SECTION_RAM void prv_ram_wait(const struct prv_op *op, uint32_t busy) {
  while ((pbl_readl(op->base + PAC55XX_MEMCTL_MEMSTATUS_OFFSET) & busy) != 0U) {
  }
}

// Runs from RAM: the CPU cannot read the flash while it programs or erases
static PBL_SECTION_RAM void prv_ram_program(const struct prv_op *op, uintptr_t dst,
                                            const uint32_t *words, uint32_t num_lines) {
  uint32_t memctl = pbl_readl(op->base + PAC55XX_MEMCTL_MEMCTL_OFFSET);

  prv_ram_memctl(op, op->memctl & ~MEMCTL_MEMCTL_WRITEWORDCNT_MASK);
  pbl_writel(MEMCTL_FLASHLOCK_FLASH, op->base + PAC55XX_MEMCTL_FLASHLOCK_OFFSET);

  // The fourth word of a line programs it
  for (uint32_t i = 0U; i < num_lines * LINE_WORDS; i++) {
    pbl_writel(words[i], dst + 4U * i);
    if ((i % LINE_WORDS) == LINE_WORDS - 1U) {
      prv_ram_wait(op, MEMCTL_MEMSTATUS_WBUSY);
    }
  }

  for (volatile uint32_t n = op->settle_loops; n > 0U; n--) {
  }

  prv_ram_memctl(op, memctl);
  pbl_writel(0U, op->base + PAC55XX_MEMCTL_FLASHLOCK_OFFSET);
}

static PBL_SECTION_RAM void prv_ram_erase(const struct prv_op *op, uint32_t page) {
  uint32_t memctl = pbl_readl(op->base + PAC55XX_MEMCTL_MEMCTL_OFFSET);

  prv_ram_memctl(op, op->memctl);
  pbl_writel(MEMCTL_FLASHLOCK_FLASH, op->base + PAC55XX_MEMCTL_FLASHLOCK_OFFSET);
  pbl_writel(page, op->base + PAC55XX_MEMCTL_FLASHPAGE_OFFSET);
  pbl_writel(MEMCTL_FLASHERASE_PAGE, op->base + PAC55XX_MEMCTL_FLASHERASE_OFFSET);
  prv_ram_wait(op, MEMCTL_MEMSTATUS_EBUSY);

  prv_ram_memctl(op, memctl);
  pbl_writel(0U, op->base + PAC55XX_MEMCTL_FLASHLOCK_OFFSET);
}

static int prv_op_init(const struct pbl_flash_pac55xx *pac, struct prv_op *op) {
  uint64_t hclk_mhz;
  uint64_t hclk_hz;
  uint32_t div;
  int ret;

  ret = pbl_clk_get_rate(&pac->clk, &hclk_mhz);
  if (ret != 0) {
    return ret;
  }

  hclk_hz = hclk_mhz / PBL_MILLIHZ_PER_HZ;
  div = PBL_CLAMP((uint32_t)PBL_DIV_ROUND_CLOSEST(hclk_hz, MCLK_HZ), 1U, MCLKDIV_MAX);
  if (hclk_hz / div < MCLK_MIN_HZ || hclk_hz / div > MCLK_MAX_HZ) {
    return -ENOTSUP;
  }

  op->base = pac->base;
  op->memctl = (pbl_readl(pac->base + PAC55XX_MEMCTL_MEMCTL_OFFSET) & ~MEMCTL_MEMCTL_MCLKDIV_MASK) |
               PBL_FIELD_PREP(MEMCTL_MEMCTL_MCLKDIV_MASK, div - 1U) | MEMCTL_MEMCTL_MCLKSEL;
  op->settle_loops = (uint32_t)PBL_DIV_ROUND_UP(hclk_hz * SETTLE_US, 1000000U);

  return 0;
}

static int prv_read(const struct pbl_flash *flash, uint32_t addr, void *buf, size_t len) {
  memcpy(buf, (const void *)(prv_pac(flash)->mem + addr), len);

  return 0;
}

// Bytes around the data keep their value: programming erased bits leaves them so
static int prv_write(const struct pbl_flash *flash, uint32_t addr, const void *buf, size_t len) {
  const struct pbl_flash_pac55xx *pac = prv_pac(flash);
  const uint8_t *src = buf;
  uint32_t words[CHUNK_LINES * LINE_WORDS];
  struct prv_op op;
  int ret;

  ret = prv_op_init(pac, &op);
  if (ret != 0) {
    return ret;
  }

  while (len > 0U) {
    uint32_t start = addr & ~(LINE_SIZE - 1U);
    uint32_t skip = addr - start;
    uint32_t n = PBL_MIN(len, sizeof(words) - skip);
    uint32_t num_lines = PBL_DIV_ROUND_UP(skip + n, LINE_SIZE);

    memset(words, ERASED_BYTE, num_lines * LINE_SIZE);
    memcpy((uint8_t *)words + skip, src, n);

    pbl_irq_lock();
    prv_ram_program(&op, pac->mem + start, words, num_lines);
    pbl_irq_unlock();

    addr += n;
    src += n;
    len -= n;
  }

  return 0;
}

static int prv_erase(const struct pbl_flash *flash, uint32_t addr, uint32_t size) {
  const struct pbl_flash_pac55xx *pac = prv_pac(flash);
  struct prv_op op;
  int ret;

  ret = prv_op_init(pac, &op);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t page = addr / PAGE_SIZE; page < (addr + size) / PAGE_SIZE; page++) {
    pbl_irq_lock();
    prv_ram_erase(&op, page);
    pbl_irq_unlock();
  }

  return 1;
}

const struct pbl_flash_ops pbl_flash_pac55xx_ops = {
  .read = prv_read,
  .write = prv_write,
  .erase = prv_erase,
};

#include PBL_DT_INSTANCES(qorvo_pac55723_memctl)
