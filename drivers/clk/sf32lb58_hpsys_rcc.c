/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk/sf32lb58.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/kernel/time.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb58_hpsys_cfg.h>
#include <hardware/sf32lb58_hpsys_rcc.h>

#define NUM_GATES 64U

#define DLL_STEP_HZ  24000000U
#define DLL_STG_MAX  15U
#define DLL_LOCK_US  10U
#define DLL_READY_US 1000U
#define HDIV_MAX     255U
#define PDIV_MAX     7U
#define USBC_DIV_MAX 7U
// The rates the vendor runs them at
#define PCLK_MAX_HZ    60000000U
#define PCLK2_MAX_HZ   7500000U
#define MILLIHZ_PER_HZ 1000U

// The clock each gate gates. The audio blocks pick their own kernel clock, so their gates are on
// the bus clock.
static const uint8_t s_gate_parents[NUM_GATES] = {
  [SF32LB58_HPSYS_CLK_DMAC1] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_MAILBOX1] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_PINMUX1] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_USART1] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_USART2] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_EZIP1] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_EPIC] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_LCDC1] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_I2S1] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_I2S2] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_SYSCFG1] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_EFUSEC] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_AES] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_CRC1] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_TRNG] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_GPTIM1] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_GPTIM2] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_BTIM1] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_BTIM2] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_SPI1] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_SPI2] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_EXTDMA] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_DMAC2] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_I2C1] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_I2C2] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_GPIO1] = SF32LB58_HPSYS_CLK_HCLK,
  [SF32LB58_HPSYS_CLK_MPI1] = SF32LB58_HPSYS_CLK_MPI1_K,
  [SF32LB58_HPSYS_CLK_MPI2] = SF32LB58_HPSYS_CLK_MPI2_K,
  [SF32LB58_HPSYS_CLK_MPI3] = SF32LB58_HPSYS_CLK_MPI3_K,
  [SF32LB58_HPSYS_CLK_SDMMC1] = SF32LB58_HPSYS_CLK_SDMMC_K,
  [SF32LB58_HPSYS_CLK_SDMMC2] = SF32LB58_HPSYS_CLK_SDMMC_K,
  [SF32LB58_HPSYS_CLK_USBC] = SF32LB58_HPSYS_CLK_USBC_K,
  [SF32LB58_HPSYS_CLK_I2C3] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_ATIM1] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_ATIM2] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_MPI4] = SF32LB58_HPSYS_CLK_MPI4_K,
  [SF32LB58_HPSYS_CLK_USART3] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_CAN1] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_CAN2] = SF32LB58_HPSYS_CLK_PERI,
  [SF32LB58_HPSYS_CLK_AUDCODEC] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_AUDPRC] = SF32LB58_HPSYS_CLK_PCLK,
  [SF32LB58_HPSYS_CLK_I2C4] = SF32LB58_HPSYS_CLK_PERI,
};

static const struct pbl_clk_sf32lb58_hpsys_rcc *prv_rcc(const struct pbl_clk_controller *ctrl) {
  return PBL_CONTAINER_OF(ctrl, const struct pbl_clk_sf32lb58_hpsys_rcc, ctrl);
}

static uint32_t prv_read(const struct pbl_clk_controller *ctrl, uint32_t offset) {
  return pbl_readl(prv_rcc(ctrl)->base + offset);
}

static void prv_modify(const struct pbl_clk_controller *ctrl, uint32_t offset, uint32_t clear,
                       uint32_t set) {
  pbl_modifyl(clear, set, prv_rcc(ctrl)->base + offset);
}

static inline uint32_t prv_gate_offset(uint32_t id) {
  return SF32LB58_HPSYS_RCC_ENR1_OFFSET + ((id >> 5) << 2);
}

static bool prv_sys_on_dll1(const struct pbl_clk_controller *ctrl) {
  uint32_t csr = prv_read(ctrl, SF32LB58_HPSYS_RCC_CSR_OFFSET);

  return (csr & HPSYS_RCC_CSR_SEL_SYS_LP) == 0U &&
         PBL_FIELD_GET(HPSYS_RCC_CSR_SEL_SYS_MASK, csr) == HPSYS_RCC_CSR_SEL_SYS_DLL1;
}

// DLL1 to DLL3 count from 1, 0 is not a DLL
static uint32_t prv_dll_num(uint32_t id) {
  switch (id) {
    case SF32LB58_HPSYS_CLK_DLL1:
      return 1U;
    case SF32LB58_HPSYS_CLK_DLL2:
      return 2U;
    case SF32LB58_HPSYS_CLK_DLL3:
      return 3U;
    default:
      return 0U;
  }
}

static uint32_t prv_dll_offset(uint32_t id) {
  return SF32LB58_HPSYS_RCC_DLL1CR_OFFSET + ((prv_dll_num(id) - 1U) << 2);
}

// The CSR field of a kernel clock of the memory and SD card controllers, 0 for the other clocks
static uint32_t prv_mem_sel_mask(uint32_t id) {
  switch (id) {
    case SF32LB58_HPSYS_CLK_MPI1_K:
      return HPSYS_RCC_CSR_SEL_MPI1_MASK;
    case SF32LB58_HPSYS_CLK_MPI2_K:
      return HPSYS_RCC_CSR_SEL_MPI2_MASK;
    case SF32LB58_HPSYS_CLK_MPI3_K:
      return HPSYS_RCC_CSR_SEL_MPI3_MASK;
    case SF32LB58_HPSYS_CLK_MPI4_K:
      return HPSYS_RCC_CSR_SEL_MPI4_MASK;
    case SF32LB58_HPSYS_CLK_SDMMC_K:
      return HPSYS_RCC_CSR_SEL_SDMMC_MASK;
    default:
      return 0U;
  }
}

// Whether a memory or SD card controller has a DLL selected
static bool prv_mem_on_dll(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const uint32_t csr = prv_read(ctrl, SF32LB58_HPSYS_RCC_CSR_OFFSET);

  for (uint32_t k = SF32LB58_HPSYS_CLK_MPI1_K; k <= SF32LB58_HPSYS_CLK_SDMMC_K; k++) {
    if (PBL_FIELD_GET(prv_mem_sel_mask(k), csr) == prv_dll_num(id)) {
      return true;
    }
  }

  return false;
}

static int prv_dll_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  const uintptr_t reg = prv_rcc(ctrl)->base + prv_dll_offset(id);
  uint32_t cr = pbl_readl(reg);

  if ((cr & (HPSYS_RCC_DLLCR_EN | HPSYS_RCC_DLLCR_READY)) ==
      (HPSYS_RCC_DLLCR_EN | HPSYS_RCC_DLLCR_READY)) {
    return 0;
  }

  // The DLLs run from the HPSYS bandgap
  pbl_modifyl(0U, HPSYS_CFG_CAU2_CR_HPBG_VDDPSW_EN | HPSYS_CFG_CAU2_CR_HPBG_EN,
              prv_rcc(ctrl)->cfg + SF32LB58_HPSYS_CFG_CAU2_CR_OFFSET);

  cr &= ~(HPSYS_RCC_DLLCR_EN | HPSYS_RCC_DLLCR_OUT_DIV2_EN);
  cr |= HPSYS_RCC_DLLCR_IN_DIV2_EN;
  pbl_writel(cr, reg);
  pbl_writel(cr | HPSYS_RCC_DLLCR_EN, reg);

  pbl_busy_wait_us(DLL_LOCK_US);

  return PBL_POLL_BUSY_US((pbl_readl(reg) & HPSYS_RCC_DLLCR_READY) != 0U, 1U, DLL_READY_US);
}

static int prv_enable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  if (id < NUM_GATES) {
    prv_modify(ctrl, prv_gate_offset(id), 0U, PBL_BIT(id & 31U));
  } else if (prv_dll_num(id) != 0U) {
    return prv_dll_enable(ctrl, id);
  }

  return 0;
}

static int prv_disable(const struct pbl_clk_controller *ctrl, uint32_t id) {
  if (id < NUM_GATES) {
    prv_modify(ctrl, prv_gate_offset(id), PBL_BIT(id & 31U), 0U);
  } else if (prv_dll_num(id) != 0U) {
    if ((id == SF32LB58_HPSYS_CLK_DLL1 && prv_sys_on_dll1(ctrl)) || prv_mem_on_dll(ctrl, id)) {
      return -EBUSY;
    }
    prv_modify(ctrl, prv_dll_offset(id), HPSYS_RCC_DLLCR_EN, 0U);
  }

  return 0;
}

static int prv_get_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t parent_mhz,
                        uint64_t *rate_mhz) {
  uint32_t cfgr = prv_read(ctrl, SF32LB58_HPSYS_RCC_CFGR_OFFSET);
  uint32_t dll;
  uint32_t div;

  switch (id) {
    case SF32LB58_HPSYS_CLK_DLL1:
    case SF32LB58_HPSYS_CLK_DLL2:
    case SF32LB58_HPSYS_CLK_DLL3:
      dll = prv_read(ctrl, prv_dll_offset(id));
      if ((dll & HPSYS_RCC_DLLCR_EN) == 0U) {
        return -ENODEV;
      }
      *rate_mhz =
          (PBL_FIELD_GET(HPSYS_RCC_DLLCR_STG_MASK, dll) + 1ULL) * DLL_STEP_HZ * MILLIHZ_PER_HZ;
      if ((dll & HPSYS_RCC_DLLCR_OUT_DIV2_EN) != 0U) {
        *rate_mhz /= 2U;
      }
      break;
    case SF32LB58_HPSYS_CLK_HCLK:
      *rate_mhz = parent_mhz / PBL_MAX(PBL_FIELD_GET(HPSYS_RCC_CFGR_HDIV_MASK, cfgr), 1U);
      break;
    case SF32LB58_HPSYS_CLK_PCLK:
      *rate_mhz = parent_mhz >> PBL_FIELD_GET(HPSYS_RCC_CFGR_PDIV1_MASK, cfgr);
      break;
    case SF32LB58_HPSYS_CLK_PCLK2:
      *rate_mhz = parent_mhz >> PBL_FIELD_GET(HPSYS_RCC_CFGR_PDIV2_MASK, cfgr);
      break;
    case SF32LB58_HPSYS_CLK_USBC_K:
      div =
          PBL_FIELD_GET(HPSYS_RCC_USBCR_DIV_MASK, prv_read(ctrl, SF32LB58_HPSYS_RCC_USBCR_OFFSET));
      *rate_mhz = parent_mhz / PBL_MAX(div, 1U);
      break;
    default:
      *rate_mhz = parent_mhz;
      break;
  }

  return *rate_mhz != 0U ? 0 : -ENODEV;
}

static int prv_sys_parent(const struct pbl_clk_controller *ctrl, uint32_t csr,
                          struct pbl_clk *parent) {
  if ((csr & HPSYS_RCC_CSR_SEL_SYS_LP) != 0U) {
    return -ENOENT;
  }

  switch (PBL_FIELD_GET(HPSYS_RCC_CSR_SEL_SYS_MASK, csr)) {
    case HPSYS_RCC_CSR_SEL_SYS_HRC48:
      *parent = prv_rcc(ctrl)->hrc48;
      return 0;
    case HPSYS_RCC_CSR_SEL_SYS_HXT48:
      *parent = prv_rcc(ctrl)->hxt48;
      return 0;
    case HPSYS_RCC_CSR_SEL_SYS_DLL1:
      *parent = (struct pbl_clk)PBL_CLK(ctrl, SF32LB58_HPSYS_CLK_DLL1);
      return 0;
    default:
      return -ENOENT;
  }
}

static uint32_t prv_mem_parent(uint32_t id, uint32_t csr) {
  switch (PBL_FIELD_GET(prv_mem_sel_mask(id), csr)) {
    case 1U:
      return SF32LB58_HPSYS_CLK_DLL1;
    case 2U:
      return SF32LB58_HPSYS_CLK_DLL2;
    case 3U:
      return SF32LB58_HPSYS_CLK_DLL3;
    default:
      return SF32LB58_HPSYS_CLK_SYS;
  }
}

static int prv_get_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          struct pbl_clk *parent) {
  uint32_t csr = prv_read(ctrl, SF32LB58_HPSYS_RCC_CSR_OFFSET);
  uint32_t parent_id;

  switch (id) {
    case SF32LB58_HPSYS_CLK_SYS:
      return prv_sys_parent(ctrl, csr, parent);
    case SF32LB58_HPSYS_CLK_DLL1:
    case SF32LB58_HPSYS_CLK_DLL2:
    case SF32LB58_HPSYS_CLK_DLL3:
      *parent = prv_rcc(ctrl)->hxt48_dll;
      return 0;
    case SF32LB58_HPSYS_CLK_PERI:
      *parent = (csr & HPSYS_RCC_CSR_SEL_PERI) != 0U ? prv_rcc(ctrl)->hxt48 : prv_rcc(ctrl)->hrc48;
      return 0;
    case SF32LB58_HPSYS_CLK_HCLK:
      parent_id = SF32LB58_HPSYS_CLK_SYS;
      break;
    case SF32LB58_HPSYS_CLK_PCLK:
    case SF32LB58_HPSYS_CLK_PCLK2:
      parent_id = SF32LB58_HPSYS_CLK_HCLK;
      break;
    case SF32LB58_HPSYS_CLK_MPI1_K:
    case SF32LB58_HPSYS_CLK_MPI2_K:
    case SF32LB58_HPSYS_CLK_MPI3_K:
    case SF32LB58_HPSYS_CLK_MPI4_K:
    case SF32LB58_HPSYS_CLK_SDMMC_K:
      parent_id = prv_mem_parent(id, csr);
      break;
    case SF32LB58_HPSYS_CLK_USBC_K:
      if ((csr & HPSYS_RCC_CSR_SEL_USBC) != 0U) {
        return -ENOENT;
      }
      parent_id = SF32LB58_HPSYS_CLK_SYS;
      break;
    default:
      if (id >= NUM_GATES || s_gate_parents[id] == 0U) {
        return -ENOENT;
      }
      parent_id = s_gate_parents[id];
      break;
  }

  *parent = (struct pbl_clk)PBL_CLK(ctrl, parent_id);

  return 0;
}

// Raises the APB dividers so that the APB clocks stay within their limits at an HCLK rate
static void prv_limit_pclks(const struct pbl_clk_controller *ctrl, uint64_t hclk_mhz) {
  uint32_t cfgr = prv_read(ctrl, SF32LB58_HPSYS_RCC_CFGR_OFFSET);
  uint32_t pdiv1 = PBL_FIELD_GET(HPSYS_RCC_CFGR_PDIV1_MASK, cfgr);
  uint32_t pdiv2 = PBL_FIELD_GET(HPSYS_RCC_CFGR_PDIV2_MASK, cfgr);

  while ((hclk_mhz >> pdiv1) > (uint64_t)PCLK_MAX_HZ * MILLIHZ_PER_HZ && pdiv1 < PDIV_MAX) {
    pdiv1++;
  }
  while ((hclk_mhz >> pdiv2) > (uint64_t)PCLK2_MAX_HZ * MILLIHZ_PER_HZ && pdiv2 < PDIV_MAX) {
    pdiv2++;
  }

  prv_modify(ctrl, SF32LB58_HPSYS_RCC_CFGR_OFFSET,
             HPSYS_RCC_CFGR_PDIV1_MASK | HPSYS_RCC_CFGR_PDIV2_MASK,
             PBL_FIELD_PREP(HPSYS_RCC_CFGR_PDIV1_MASK, pdiv1) |
                 PBL_FIELD_PREP(HPSYS_RCC_CFGR_PDIV2_MASK, pdiv2));
}

// Switches clk_hpsys, keeping the APB clocks within their limits whatever the new rate
static void prv_sys_select(const struct pbl_clk_controller *ctrl, uint32_t sel, uint64_t sys_mhz) {
  uint32_t hdiv = PBL_MAX(
      PBL_FIELD_GET(HPSYS_RCC_CFGR_HDIV_MASK, prv_read(ctrl, SF32LB58_HPSYS_RCC_CFGR_OFFSET)), 1U);

  prv_limit_pclks(ctrl, sys_mhz / hdiv);
  prv_modify(ctrl, SF32LB58_HPSYS_RCC_CSR_OFFSET,
             HPSYS_RCC_CSR_SEL_SYS_MASK | HPSYS_RCC_CSR_SEL_SYS_LP,
             PBL_FIELD_PREP(HPSYS_RCC_CSR_SEL_SYS_MASK, sel));
  pbl_cycles_per_sec_set((uint32_t)(sys_mhz / hdiv / MILLIHZ_PER_HZ));
}

static int prv_set_mem_parent(const struct pbl_clk_controller *ctrl, uint32_t mask,
                              const struct pbl_clk *parent) {
  uint32_t sel;

  if (parent->ctrl != ctrl) {
    return -EINVAL;
  }

  sel = prv_dll_num(parent->id);
  if (sel == 0U) {
    if (parent->id != SF32LB58_HPSYS_CLK_SYS) {
      return -EINVAL;
    }
    sel = HPSYS_RCC_CSR_SEL_MEM_SYS;
  }

  prv_modify(ctrl, SF32LB58_HPSYS_RCC_CSR_OFFSET, mask, PBL_FIELD_PREP(mask, sel));

  return 0;
}

static int prv_set_parent(const struct pbl_clk_controller *ctrl, uint32_t id,
                          const struct pbl_clk *parent) {
  const struct pbl_clk_sf32lb58_hpsys_rcc *rcc = prv_rcc(ctrl);
  const bool hxt48 = pbl_clk_eq(parent, &rcc->hxt48);
  uint64_t rate_mhz = 0U;
  uint32_t sel;
  int ret;

  if (id == SF32LB58_HPSYS_CLK_PERI) {
    if (!hxt48 && !pbl_clk_eq(parent, &rcc->hrc48)) {
      return -EINVAL;
    }
    prv_modify(ctrl, SF32LB58_HPSYS_RCC_CSR_OFFSET, HPSYS_RCC_CSR_SEL_PERI,
               hxt48 ? HPSYS_RCC_CSR_SEL_PERI : 0U);
    return 0;
  }

  if (prv_mem_sel_mask(id) != 0U) {
    return prv_set_mem_parent(ctrl, prv_mem_sel_mask(id), parent);
  }

  if (id == SF32LB58_HPSYS_CLK_USBC_K) {
    if (!pbl_clk_eq(parent, &(struct pbl_clk)PBL_CLK(ctrl, SF32LB58_HPSYS_CLK_SYS))) {
      return -EINVAL;
    }
    prv_modify(ctrl, SF32LB58_HPSYS_RCC_CSR_OFFSET, HPSYS_RCC_CSR_SEL_USBC, 0U);
    return 0;
  }

  if (id != SF32LB58_HPSYS_CLK_SYS) {
    return -EINVAL;
  }

  if (hxt48) {
    sel = HPSYS_RCC_CSR_SEL_SYS_HXT48;
  } else if (pbl_clk_eq(parent, &rcc->hrc48)) {
    sel = HPSYS_RCC_CSR_SEL_SYS_HRC48;
  } else if (pbl_clk_eq(parent, &(struct pbl_clk)PBL_CLK(ctrl, SF32LB58_HPSYS_CLK_DLL1))) {
    sel = HPSYS_RCC_CSR_SEL_SYS_DLL1;
  } else {
    return -EINVAL;
  }

  ret = pbl_clk_get_rate(parent, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  prv_sys_select(ctrl, sel, rate_mhz);

  return 0;
}

// Reprograms a running DLL, moving clk_hpsys to HXT48 for the time if it runs from it
static int prv_dll_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz) {
  const uint64_t step_mhz = (uint64_t)DLL_STEP_HZ * MILLIHZ_PER_HZ;
  const uint32_t offset = prv_dll_offset(id);
  const uint32_t cr = prv_read(ctrl, offset);
  uint64_t hxt48_mhz = 0U;
  uint32_t stg;
  bool sys_on;
  int ret;

  if (rate_mhz < step_mhz || rate_mhz % step_mhz != 0U || rate_mhz / step_mhz - 1U > DLL_STG_MAX) {
    return -EINVAL;
  }
  stg = PBL_FIELD_PREP(HPSYS_RCC_DLLCR_STG_MASK, (uint32_t)(rate_mhz / step_mhz - 1U));

  if ((cr & HPSYS_RCC_DLLCR_EN) == 0U) {
    prv_modify(ctrl, offset, HPSYS_RCC_DLLCR_STG_MASK, stg);
    return 0;
  }

  // Left running at this rate by an earlier image
  if ((cr & (HPSYS_RCC_DLLCR_READY | HPSYS_RCC_DLLCR_OUT_DIV2_EN | HPSYS_RCC_DLLCR_STG_MASK)) ==
      (HPSYS_RCC_DLLCR_READY | stg)) {
    return 0;
  }

  if (prv_mem_on_dll(ctrl, id)) {
    return -EBUSY;
  }

  sys_on = id == SF32LB58_HPSYS_CLK_DLL1 && prv_sys_on_dll1(ctrl);
  if (sys_on) {
    ret = pbl_clk_get_rate(&prv_rcc(ctrl)->hxt48, &hxt48_mhz);
    if (ret != 0) {
      return ret;
    }
    prv_sys_select(ctrl, HPSYS_RCC_CSR_SEL_SYS_HXT48, hxt48_mhz);
  }

  prv_modify(ctrl, offset, HPSYS_RCC_DLLCR_EN | HPSYS_RCC_DLLCR_STG_MASK, stg);
  ret = prv_dll_enable(ctrl, id);

  if (sys_on && ret == 0) {
    prv_sys_select(ctrl, HPSYS_RCC_CSR_SEL_SYS_DLL1, rate_mhz);
  }

  return ret;
}

static int prv_set_rate(const struct pbl_clk_controller *ctrl, uint32_t id, uint64_t rate_mhz,
                        uint64_t parent_mhz) {
  uint32_t mask = HPSYS_RCC_CFGR_PDIV1_MASK;
  uint32_t max_hz = PCLK_MAX_HZ;
  uint32_t div;
  uint32_t pdiv;

  if (prv_dll_num(id) != 0U) {
    return prv_dll_set_rate(ctrl, id, rate_mhz);
  }

  if (rate_mhz == 0U || parent_mhz % rate_mhz != 0U) {
    return -EINVAL;
  }
  div = (uint32_t)(parent_mhz / rate_mhz);

  switch (id) {
    case SF32LB58_HPSYS_CLK_HCLK:
      if (div > HDIV_MAX) {
        return -EINVAL;
      }
      prv_limit_pclks(ctrl, rate_mhz);
      prv_modify(ctrl, SF32LB58_HPSYS_RCC_CFGR_OFFSET, HPSYS_RCC_CFGR_HDIV_MASK,
                 PBL_FIELD_PREP(HPSYS_RCC_CFGR_HDIV_MASK, div));
      pbl_cycles_per_sec_set((uint32_t)(rate_mhz / MILLIHZ_PER_HZ));
      return 0;
    case SF32LB58_HPSYS_CLK_PCLK2:
      mask = HPSYS_RCC_CFGR_PDIV2_MASK;
      max_hz = PCLK2_MAX_HZ;
      break;
    case SF32LB58_HPSYS_CLK_PCLK:
      break;
    case SF32LB58_HPSYS_CLK_USBC_K:
      if (div > USBC_DIV_MAX) {
        return -EINVAL;
      }
      prv_modify(ctrl, SF32LB58_HPSYS_RCC_USBCR_OFFSET, HPSYS_RCC_USBCR_DIV_MASK,
                 PBL_FIELD_PREP(HPSYS_RCC_USBCR_DIV_MASK, div));
      return 0;
    default:
      return -EINVAL;
  }

  pdiv = (uint32_t)PBL_CTZ(div);
  if ((div & (div - 1U)) != 0U || pdiv > PDIV_MAX || rate_mhz > (uint64_t)max_hz * MILLIHZ_PER_HZ) {
    return -EINVAL;
  }

  prv_modify(ctrl, SF32LB58_HPSYS_RCC_CFGR_OFFSET, mask, PBL_FIELD_PREP(mask, pdiv));

  return 0;
}

int pbl_clk_sf32lb58_hpsys_rcc_init(const struct pbl_device *dev) {
  const struct pbl_clk_sf32lb58_hpsys_rcc *rcc =
      PBL_CONTAINER_OF(dev, const struct pbl_clk_sf32lb58_hpsys_rcc, ctrl.dev);
  int ret;

  // The CPU runs from it
  ret = pbl_clk_enable(&(struct pbl_clk)PBL_CLK(&rcc->ctrl, SF32LB58_HPSYS_CLK_SYS));
  if (ret != 0) {
    return ret;
  }

  return pbl_clk_assign(rcc->assigned);
}

const struct pbl_clk_controller_ops pbl_clk_sf32lb58_hpsys_rcc_ops = {
  .enable = prv_enable,
  .disable = prv_disable,
  .get_rate = prv_get_rate,
  .get_parent = prv_get_parent,
  .set_parent = prv_set_parent,
  .set_rate = prv_set_rate,
};

#include PBL_DT_INSTANCES(sifli_sf32lb58_hpsys_rcc_clk)
