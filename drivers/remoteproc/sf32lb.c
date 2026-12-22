/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "sf32lb_priv.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/remoteproc/sf32lb.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/work.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <lpsys.h>
#ifndef CONFIG_SOC_SF32LB57
#include <revid.h>
#endif
#ifdef CONFIG_SOC_SF32LB52_REV_A
#include <lcpu_image_rev_a.h>
#endif

// LCPU ROM layout of its SRAM region
#define LCPU_CODE_OFFSET 0x0000U
#define LCPU_CODE_SIZE   0x500U
#define LCPU_IMAGE_SIZE  0x1800U
#define LCPU_EM_OFFSET   0x8000U
#define LCPU_EM_SIZE     0x5000U

// The LCPU loads at these rates, or slower
#define LCPU_LOAD_HCLK_HZ  24000000ULL
#define LCPU_LOAD_PCLK_HZ  12000000ULL
#define LCPU_LOAD_PCLK2_HZ 750000ULL
#define LCPU_BOOT_DELAY_US 5000U

// LCPU ROM configuration block, in its SRAM region
#define ROM_CFG_OFFSET    0xfdc0U
#define ROM_CFG_A4_OFFSET 0x2a00U
#define ROM_CFG_SIZE      0x40U
#define ROM_CFG_A4_SIZE   0xccU
#define ROM_CFG_57_OFFSET 0x13800U
#define ROM_CFG_57_SIZE   0x100U
#define ROM_CFG_MAGIC     0x45457878U

// TX power table the SF32LB57 LCPU reads
#define RF_CONFIG_57_OFFSET 0x13900U

#define ROM_CFG_LPCYCLE_CURR     4U
#define ROM_CFG_WDT_TIME         12U
#define ROM_CFG_WDT_STATUS       16U
#define ROM_CFG_BT_TX_PWR        20U
#define ROM_CFG_WDT_CLK          24U
#define ROM_CFG_XTAL_ENABLED     26U
#define ROM_CFG_RC_CAL_IN_L      27U
#define ROM_CFG_A4_BT_KE_BUF     128U
#define ROM_CFG_A4_BT_CONFIG     172U
#define ROM_CFG_A4_HCPU_TX_QUEUE 200U

#define LXT32_HZ 32768U

struct lcpu_bt_config {
  uint32_t bit_valid;
  uint32_t max_sleep_time;
  uint8_t controller_enable_bit;
  uint8_t lld_prog_delay;
  uint8_t lld_prog_delay_min;
  uint8_t default_sleep_mode;
  uint8_t default_sleep_enabled;
  uint8_t default_xtal_enabled;
  uint8_t default_rc_cycle;
  uint8_t default_swprofiling_cfg;
  uint8_t boot_mode;
  uint8_t is_fpga;
  uint8_t en_inq_filter;
  uint8_t support_3m;
  uint8_t sco_cfg;
};
static_assert(sizeof(struct lcpu_bt_config) == 24U, "ROM layout");

struct lcpu_ke_buf_config {
  uint32_t bit_valid;
  uint32_t buf[6];
  uint16_t size[6];
  int8_t max_nb_of_hci_completed;
};
static_assert(sizeof(struct lcpu_ke_buf_config) == 44U, "ROM layout");

static const struct pbl_rproc_sf32lb *prv_lcpu(const struct pbl_rproc *rproc) {
  return PBL_CONTAINER_OF(rproc, const struct pbl_rproc_sf32lb, rproc);
}

#if defined(CONFIG_SOC_SF32LB57)
#define ROM_CFG_BLOCK_OFFSET ROM_CFG_57_OFFSET
#define ROM_CFG_BLOCK_SIZE   ROM_CFG_57_SIZE
#elif defined(CONFIG_SOC_SF32LB52_REV_A)
#define ROM_CFG_BLOCK_OFFSET ROM_CFG_OFFSET
#define ROM_CFG_BLOCK_SIZE   ROM_CFG_SIZE
#else
#define ROM_CFG_BLOCK_OFFSET ROM_CFG_A4_OFFSET
#define ROM_CFG_BLOCK_SIZE   ROM_CFG_A4_SIZE
#endif

#ifdef CONFIG_SOC_SF32LB52_REV_A
static_assert(sizeof(sf32lb52_rev_a_lcpu_image) <= LCPU_IMAGE_SIZE);
#endif

// The memory layout is that of the revision of the part the image is for
static bool prv_rev_supported(void) {
#if defined(CONFIG_SOC_SF32LB57)
  return true;
#elif defined(CONFIG_SOC_SF32LB52_REV_A)
  return soc_sf32lb52_revid() < HPSYS_CFG_IDR_REVID_A4;
#else
  return soc_sf32lb52_revid() >= HPSYS_CFG_IDR_REVID_A4;
#endif
}

static bool s_config_ready;

// Cleared once, as the LCPU keeps its own values across restarts
static uint8_t *prv_config(const struct pbl_rproc_sf32lb *lcpu) {
  uint8_t *config = (uint8_t *)(lcpu->sram.base + ROM_CFG_BLOCK_OFFSET);
  const uint32_t magic = ROM_CFG_MAGIC;

  if (!s_config_ready) {
    memset(config, 0, ROM_CFG_BLOCK_SIZE);
    memcpy(config, &magic, sizeof(magic));
    s_config_ready = true;
  }

  return config;
}

#ifdef CONFIG_SOC_SF32LB57
// Without the crystal the SF32LB57 LCPU times its sleep from the RC oscillator frequency, in Hz,
// which follows its calibration
static const struct pbl_rproc_sf32lb *s_lp_lcpu;
static uint64_t s_lp_rate_mhz;

static void prv_lpcycle_set(uint8_t *config, uint64_t rate_mhz) {
  const float lp_hz = (float)rate_mhz / 1000.0f;

  if (rate_mhz != 0U && rate_mhz != LXT32_HZ * 1000ULL) {
    memcpy(config + ROM_CFG_LPCYCLE_CURR, &lp_hz, sizeof(lp_hz));
  }
}

static void prv_lpcycle_work(struct pbl_work *work) {
  uint64_t rate_mhz;

  if (!s_config_ready) {
    return;
  }

  pbl_irq_lock();
  rate_mhz = s_lp_rate_mhz;
  pbl_irq_unlock();

  soc_sf32lb_lpsys_wake();
  prv_lpcycle_set(prv_config(s_lp_lcpu), rate_mhz);
  soc_sf32lb_lpsys_release();
}

static PBL_WORK_DEFINE(s_lpcycle_work, prv_lpcycle_work);

static void prv_lpclk_changed(struct pbl_clk_notifier *nb, uint64_t rate_mhz) {
  pbl_irq_lock();
  s_lp_rate_mhz = rate_mhz;
  pbl_irq_unlock();
  (void)pbl_work_submit(&pbl_sys_workq, &s_lpcycle_work);
}

static struct pbl_clk_notifier s_lpclk_nb = {
  .fn = prv_lpclk_changed,
};
#endif

static bool prv_xtal_enabled(const struct pbl_rproc_sf32lb *lcpu) {
  uint64_t rate_mhz;

  return pbl_clk_get_rate(&lcpu->lpclk, &rate_mhz) == 0 && rate_mhz == LXT32_HZ * 1000ULL;
}

static void prv_rom_config(const struct pbl_rproc_sf32lb *lcpu, uint8_t *config) {
  const uint8_t xtal_enabled = prv_xtal_enabled(lcpu) ? 1U : 0U;
  const uint8_t rc_cal = 1U - xtal_enabled;
  const uint32_t wdt_status = 0xffU;
  const uint32_t wdt_time = 10U;
  const uint16_t wdt_clk = 32768U;

  memcpy(config + ROM_CFG_WDT_STATUS, &wdt_status, sizeof(wdt_status));
  memcpy(config + ROM_CFG_WDT_TIME, &wdt_time, sizeof(wdt_time));
  memcpy(config + ROM_CFG_WDT_CLK, &wdt_clk, sizeof(wdt_clk));
  memcpy(config + ROM_CFG_RC_CAL_IN_L, &rc_cal, sizeof(rc_cal));

#ifdef CONFIG_SOC_SF32LB57
  if (xtal_enabled == 0U) {
    uint64_t rate_mhz;

    if (pbl_clk_get_rate(&lcpu->lpclk, &rate_mhz) == 0) {
      prv_lpcycle_set(config, rate_mhz);
    }
  }

  // As the vendor HAL configures the SF32LB57 ROM, which has its own defaults for the rest
  const struct lcpu_bt_config bt = {
    .bit_valid = PBL_BIT(6),
    .default_xtal_enabled = xtal_enabled,
  };

  memcpy(config + ROM_CFG_A4_BT_CONFIG, &bt, sizeof(bt));
#else
  memcpy(config + ROM_CFG_XTAL_ENABLED, &xtal_enabled, sizeof(xtal_enabled));

#ifndef CONFIG_SOC_SF32LB52_REV_A
  const uint32_t tx_queue = lcpu->mem.base;
  const struct lcpu_bt_config bt = {
    .bit_valid = PBL_BIT(10) | PBL_BIT(6) | PBL_BIT(2),
    .lld_prog_delay = 3U,
    .default_xtal_enabled = xtal_enabled,
    .is_fpga = 0U,
  };
  const struct lcpu_ke_buf_config ke = {
    .bit_valid = PBL_BIT(6),
    .max_nb_of_hci_completed = 6,
  };

  memcpy(config + ROM_CFG_A4_HCPU_TX_QUEUE, &tx_queue, sizeof(tx_queue));
  memcpy(config + ROM_CFG_A4_BT_CONFIG, &bt, sizeof(bt));
  memcpy(config + ROM_CFG_A4_BT_KE_BUF, &ke, sizeof(ke));
#endif
#endif
}

static int prv_load_clocks(const struct pbl_rproc_sf32lb *lcpu) {
  uint64_t rate_mhz;
  int ret;

  ret = pbl_clk_get_rate(&lcpu->hclk, &rate_mhz);
  if (ret != 0 || rate_mhz <= LCPU_LOAD_HCLK_HZ * 1000U) {
    return ret;
  }

  ret = pbl_clk_set_rate(&lcpu->hclk, LCPU_LOAD_HCLK_HZ * 1000U);
  if (ret == 0) {
    ret = pbl_clk_set_rate(&lcpu->pclk, LCPU_LOAD_PCLK_HZ * 1000U);
  }
  if (ret == 0) {
    ret = pbl_clk_set_rate(&lcpu->pclk2, LCPU_LOAD_PCLK2_HZ * 1000U);
  }

  return ret;
}

// Calibrates the radio, then hands the LCPU its TX power configuration
static void prv_rf_cal(const struct pbl_rproc_sf32lb *lcpu, uint8_t *config) {
  const struct pbl_rproc_sf32lb__rf rf = {
    .rfc = lcpu->rf.rfc,
    .phy = lcpu->rf.phy,
    .capture = lcpu->rf.capture,
    .mac = lcpu->rf.mac,
    .gpadc = lcpu->rf.gpadc,
    .dmac = lcpu->rf.dmac,
    .lpsys_rcc = lcpu->rf.lpsys_rcc,
    .hpsys_cfg = lcpu->rf.hpsys_cfg,
    .pmuc = lcpu->rf.pmuc,
    .cal = &lcpu->rf.cal,
    .dma_buf = lcpu->sram.base + LCPU_EM_OFFSET,
#ifdef CONFIG_SOC_SF32LB57
    .rf_config = lcpu->sram.base + RF_CONFIG_57_OFFSET,
#endif
  };

#ifdef CONFIG_SOC_SF32LB57
  // The SF32LB57 LCPU takes its TX power from the table instead
  pbl_rproc_sf32lb57__rf_cal(&rf);
#else
  uint32_t tx_pwr = pbl_rproc_sf32lb__rf_cal(&rf);

  memcpy(config + ROM_CFG_BT_TX_PWR, &tx_pwr, sizeof(tx_pwr));
#endif
  // calibration leaves data in the exchange memory
  memset((void *)(lcpu->sram.base + LCPU_EM_OFFSET), 0, LCPU_EM_SIZE);
}

static int prv_start(const struct pbl_rproc *rproc) {
  const struct pbl_rproc_sf32lb *lcpu = prv_lcpu(rproc);
  uint8_t *config;
  int ret;

  soc_sf32lb_lpsys_wake();
  soc_sf32lb_lpsys_halt(false);

  config = prv_config(lcpu);
  prv_rom_config(lcpu, config);

  ret = prv_load_clocks(lcpu);
  if (ret != 0) {
    soc_sf32lb_lpsys_release();
    return ret;
  }

#ifdef CONFIG_SOC_SF32LB57
  // The SF32LB57 ROM boots from its own vectors
  soc_sf32lb_lpsys_set_entry(0U, 0U);
  pbl_rproc_sf32lb__patch_install(lcpu);
  prv_rf_cal(lcpu, config);
#else
#ifdef CONFIG_SOC_SF32LB52_REV_A
  memcpy((void *)(lcpu->sram.base + LCPU_CODE_OFFSET), sf32lb52_rev_a_lcpu_image,
         sizeof(sf32lb52_rev_a_lcpu_image));
  soc_sf32lb_lpsys_set_entry(sf32lb52_rev_a_lcpu_image[0], sf32lb52_rev_a_lcpu_image[1]);
#else
  const uint32_t *vectors = (const uint32_t *)(lcpu->sram.base + LCPU_CODE_OFFSET);

  soc_sf32lb_lpsys_set_entry(vectors[0], vectors[1]);

  memset((void *)(lcpu->sram.base + LCPU_CODE_OFFSET), 0, LCPU_CODE_SIZE);
#endif
  pbl_rproc_sf32lb__patch_install(lcpu);
  prv_rf_cal(lcpu, config);
#endif

  soc_sf32lb_lpsys_run();
  soc_sf32lb_lpsys_release();

  pbl_busy_wait_us(LCPU_BOOT_DELAY_US);

  return 0;
}

static void prv_stop(const struct pbl_rproc *rproc) {
  // LPSYS_AON is only reachable while the wake request is held
  soc_sf32lb_lpsys_wake();
  soc_sf32lb_lpsys_sleep();
  soc_sf32lb_lpsys_release();
}

#ifdef CONFIG_COREDUMP
// Waking the LCPU busy-waits for its ack. If it is fully powered down this blocks until the
// watchdog reboots us, costing only the end of the dump. We reset right after, so the wake is
// never balanced.
void pbl_rproc_sf32lb_coredump_prepare(void) {
  soc_sf32lb_lpsys_wake();
}
#endif

uintptr_t pbl_rproc_sf32lb_da(const struct pbl_rproc *rproc, uintptr_t pa) {
  const struct pbl_rproc_sf32lb *lcpu = prv_lcpu(rproc);

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(lcpu->ranges); i++) {
    const struct pbl_rproc_sf32lb_range *range = &lcpu->ranges[i];

    if (pa >= range->pa && pa - range->pa < range->size) {
      return range->da + (pa - range->pa);
    }
  }

  return 0U;
}

const struct pbl_mem_region *pbl_rproc_sf32lb_get_ipc_mem(const struct pbl_rproc *rproc) {
  return &prv_lcpu(rproc)->mem;
}

const struct pbl_mem_region *pbl_rproc_sf32lb_get_sram(const struct pbl_rproc *rproc) {
  return &prv_lcpu(rproc)->sram;
}

void pbl_rproc_sf32lb_sram_get(const struct pbl_rproc *rproc) {
  (void)rproc;
  soc_sf32lb_lpsys_wake();
}

void pbl_rproc_sf32lb_sram_put(const struct pbl_rproc *rproc) {
  (void)rproc;
  soc_sf32lb_lpsys_release();
}

const struct pbl_mbox_chan *pbl_rproc_sf32lb_get_tx_chan(const struct pbl_rproc *rproc) {
  return &prv_lcpu(rproc)->tx_chan;
}

const struct pbl_mbox_chan *pbl_rproc_sf32lb_get_rx_chan(const struct pbl_rproc *rproc) {
  return &prv_lcpu(rproc)->rx_chan;
}

const struct pbl_mbox_chan *pbl_rproc_sf32lb_get_audio_tx_chan(const struct pbl_rproc *rproc) {
  return &prv_lcpu(rproc)->audio_tx_chan;
}

const struct pbl_mbox_chan *pbl_rproc_sf32lb_get_audio_rx_chan(const struct pbl_rproc *rproc) {
  return &prv_lcpu(rproc)->audio_rx_chan;
}

const struct pbl_rproc_ops pbl_rproc_sf32lb_ops = {
  .start = prv_start,
  .stop = prv_stop,
};

int pbl_rproc_sf32lb_init(const struct pbl_device *dev) {
  const struct pbl_rproc_sf32lb *lcpu =
      PBL_CONTAINER_OF(dev, const struct pbl_rproc_sf32lb, rproc.dev);

  if (lcpu->mem.size == 0U || lcpu->sram.size < LCPU_EM_OFFSET + LCPU_EM_SIZE) {
    return -EINVAL;
  }

  if (!prv_rev_supported()) {
    return -ENODEV;
  }

#ifdef CONFIG_SOC_SF32LB57
  s_lp_lcpu = lcpu;
  s_lpclk_nb.clk = lcpu->lpclk;
  pbl_clk_notifier_register(&s_lpclk_nb);
#endif

  return 0;
}

#ifdef CONFIG_SOC_SF32LB57
#include PBL_DT_INSTANCES(sifli_sf32lb57_lcpu_rproc)
#else
#include PBL_DT_INSTANCES(sifli_sf32lb52_lcpu_rproc)
#endif
