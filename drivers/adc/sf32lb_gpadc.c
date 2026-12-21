/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/adc/sf32lb_gpadc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#ifdef CONFIG_SOC_SF32LB57
#include <hardware/sf32lb57_gpadc.h>
#include <hardware/sf32lb57_hpsys_cfg.h>

#define ANAU_CR_OFFSET         SF32LB57_HPSYS_CFG_ANAU_CR_OFFSET
#define GPADC_CFG_REG1_OFFSET  SF32LB57_GPADC_CFG_REG1_OFFSET
#define GPADC_SLOT_OFFSET(n)   SF32LB57_GPADC_SLOT_OFFSET(n)
#define GPADC_RDATA_OFFSET(n)  SF32LB57_GPADC_RDATA_OFFSET(n)
#define GPADC_CTRL_REG_OFFSET  SF32LB57_GPADC_CTRL_REG_OFFSET
#define GPADC_CTRL_REG2_OFFSET SF32LB57_GPADC_CTRL_REG2_OFFSET
#define GPADC_IRQ_OFFSET       SF32LB57_GPADC_IRQ_OFFSET
#else
#include <hardware/sf32lb52_gpadc.h>
#include <hardware/sf32lb52_hpsys_cfg.h>

#define ANAU_CR_OFFSET         SF32LB52_HPSYS_CFG_ANAU_CR_OFFSET
#define GPADC_CFG_REG1_OFFSET  SF32LB52_GPADC_ADC_CFG_REG1_OFFSET
#define GPADC_SLOT_OFFSET(n)   SF32LB52_GPADC_ADC_SLOT_REG_OFFSET(n)
#define GPADC_RDATA_OFFSET(n)  SF32LB52_GPADC_ADC_RDATA_OFFSET(n)
#define GPADC_CTRL_REG_OFFSET  SF32LB52_GPADC_ADC_CTRL_REG_OFFSET
#define GPADC_CTRL_REG2_OFFSET SF32LB52_GPADC_ADC_CTRL_REG2_OFFSET
#define GPADC_IRQ_OFFSET       SF32LB52_GPADC_GPADC_IRQ_OFFSET

#define GPADC_CFG_REG1_EN_V18           GPADC_ADC_CFG_REG1_ANAU_GPADC_EN_V18
#define GPADC_CFG_REG1_SE               GPADC_ADC_CFG_REG1_ANAU_GPADC_SE
#define GPADC_CFG_REG1_MUTE             GPADC_ADC_CFG_REG1_ANAU_GPADC_MUTE
#define GPADC_CFG_REG1_LDOREF_EN        GPADC_ADC_CFG_REG1_ANAU_GPADC_LDOREF_EN
#define GPADC_CFG_REG1_VSP_MASK         GPADC_ADC_CFG_REG1_ANAU_GPADC_VSP_MASK
#define GPADC_SLOT_EN                   GPADC_ADC_SLOT0_REG_SLOT_EN
#define GPADC_SLOT_PCHNL_MASK           GPADC_ADC_SLOT0_REG_PCHNL_SEL_MASK
#define GPADC_RDATA_EVEN_MASK           GPADC_ADC_RDATA0_SLOT0_RDATA_MASK
#define GPADC_RDATA_ODD_MASK            GPADC_ADC_RDATA0_SLOT1_RDATA_MASK
#define GPADC_CTRL_REG_ADC_START        GPADC_ADC_CTRL_REG_ADC_START
#define GPADC_CTRL_REG_INIT_TIME_MASK   GPADC_ADC_CTRL_REG_INIT_TIME_MASK
#define GPADC_CTRL_REG_GPIO_TRIG_EN     GPADC_ADC_CTRL_REG_GPIO_TRIG_EN
#define GPADC_CTRL_REG_TIMER_TRIG_EN    GPADC_ADC_CTRL_REG_TIMER_TRIG_EN
#define GPADC_CTRL_REG_FRC_EN_ADC       GPADC_ADC_CTRL_REG_FRC_EN_ADC
#define GPADC_CTRL_REG_SAMP_DLY_MASK    GPADC_ADC_CTRL_REG_DATA_SAMP_DLY_MASK
#define GPADC_CTRL_REG2_SAMP_WIDTH_MASK GPADC_ADC_CTRL_REG2_SAMP_WIDTH_MASK
#define GPADC_CTRL_REG2_CONV_WIDTH_MASK GPADC_ADC_CTRL_REG2_CONV_WIDTH_MASK
#define GPADC_IRQ_ICR                   GPADC_GPADC_IRQ_GPADC_ICR
#define GPADC_IRQ_IRSR                  GPADC_GPADC_IRQ_GPADC_IRSR
#endif

#define NUM_CHANNELS PBL_ADC_SF32LB_GPADC__NUM_CHANNELS
#define NUM_SLOTS    PBL_ADC_SF32LB_GPADC__NUM_CHANNELS

// Conversion timing in cycles of the clock, a fixed 48 MHz one on the SF32LB57
struct timing {
  uint32_t samp;
  uint32_t conv;
  uint32_t dly;
};

// Timing of the factory calibration of the SF32LB52, at 36 MHz
#define CAL_RATE_MHZ   36000000000ULL
#define CAL_SAMP_WIDTH 74U
#define CAL_CONV_WIDTH 76U
#define CAL_SAMP_DLY   2U

#define INIT_TIME 8U
// Analog supply of 3.3 V
#define VSP_3V3 2U

#define SETTLE_US  200U
#define CONVERT_US 1000U
// Nominal transfer, two points of it, for a part without factory calibration
#define NOMINAL_RAW_LO     822
#define NOMINAL_UV_LO      0
#define NOMINAL_RAW_HI     3912
#define NOMINAL_UV_HI      3300000
#define NOMINAL_VBAT_UV    2010000
#define NOMINAL_VBAT_CH_UV 1000000

#define CAL_SIZE 8U
#define CAL_MV   100

#ifdef CONFIG_SOC_SF32LB52
#define VBAT_CHANNEL 7U

#define LDO_REF_VALID    PBL_BIT(3)
#define LDO_REF_SEL_MASK PBL_GENMASK(7, 4)

// Common mode of a 3.3 V supply
#define CMM_3V3 16U
#endif

PBL_LOG_MODULE_DECLARE(driver_adc, CONFIG_DRIVER_ADC_LOG_LEVEL);

static const struct pbl_adc_sf32lb_gpadc *prv_gpadc(const struct pbl_adc *adc) {
  return PBL_CONTAINER_OF(adc, const struct pbl_adc_sf32lb_gpadc, adc);
}

static inline uintptr_t prv_reg(const struct pbl_adc_sf32lb_gpadc *gpadc, uint32_t offset) {
  return gpadc->base + offset;
}

// Power the analog front end up for a conversion, and down after it
static void prv_power(const struct pbl_adc_sf32lb_gpadc *gpadc, bool on) {
  const uintptr_t anau = gpadc->cfg + ANAU_CR_OFFSET;

  if (on) {
    pbl_modifyl(0U, HPSYS_CFG_ANAU_CR_EN_VBAT_MON, anau);
    pbl_modifyl(0U, GPADC_CFG_REG1_LDOREF_EN, prv_reg(gpadc, GPADC_CFG_REG1_OFFSET));
#ifdef CONFIG_SOC_SF32LB57
    pbl_modifyl(0U, GPADC_CFG_REG2_LDO_SW_EN, prv_reg(gpadc, SF32LB57_GPADC_CFG_REG2_OFFSET));
#endif
    pbl_modifyl(GPADC_CFG_REG1_MUTE, 0U, prv_reg(gpadc, GPADC_CFG_REG1_OFFSET));
    pbl_busy_wait_us(SETTLE_US);
    pbl_modifyl(0U, GPADC_CTRL_REG_FRC_EN_ADC, prv_reg(gpadc, GPADC_CTRL_REG_OFFSET));
    pbl_busy_wait_us(SETTLE_US);
  } else {
#ifdef CONFIG_SOC_SF32LB57
    pbl_modifyl(GPADC_CFG_REG2_LDO_SW_EN, 0U, prv_reg(gpadc, SF32LB57_GPADC_CFG_REG2_OFFSET));
#endif
    pbl_modifyl(GPADC_CFG_REG1_LDOREF_EN, GPADC_CFG_REG1_MUTE,
                prv_reg(gpadc, GPADC_CFG_REG1_OFFSET));
    pbl_modifyl(GPADC_CTRL_REG_FRC_EN_ADC, 0U, prv_reg(gpadc, GPADC_CTRL_REG_OFFSET));
    pbl_modifyl(HPSYS_CFG_ANAU_CR_EN_VBAT_MON, 0U, anau);
  }
}

#ifdef CONFIG_SOC_SF32LB57
static int prv_get_timing(const struct pbl_adc_sf32lb_gpadc *gpadc, struct timing *t) {
  *t = (struct timing){.samp = 95U, .conv = 100U, .dly = 3U};

  return 0;
}
#else
// Scale a timing of the factory calibration to the ADC clock
static uint32_t prv_cycles(uint32_t cal_cycles, uint64_t rate_mhz) {
  return (uint32_t)((cal_cycles * rate_mhz + CAL_RATE_MHZ / 2U) / CAL_RATE_MHZ);
}

// The clock follows the one of the system
static int prv_get_timing(const struct pbl_adc_sf32lb_gpadc *gpadc, struct timing *t) {
  uint64_t rate;
  int ret;

  ret = pbl_clk_get_rate(&gpadc->clk, &rate);
  if (ret != 0) {
    return ret;
  }

  t->dly = prv_cycles(CAL_SAMP_DLY, rate);
  t->samp = prv_cycles(CAL_SAMP_WIDTH, rate) - t->dly;
  t->conv = prv_cycles(CAL_CONV_WIDTH, rate);

  return 0;
}
#endif

static int prv_set_timing(const struct pbl_adc_sf32lb_gpadc *gpadc) {
  struct timing t;
  int ret;

  ret = prv_get_timing(gpadc, &t);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(GPADC_CTRL_REG_SAMP_DLY_MASK, PBL_FIELD_PREP(GPADC_CTRL_REG_SAMP_DLY_MASK, t.dly),
              prv_reg(gpadc, GPADC_CTRL_REG_OFFSET));
  pbl_writel(PBL_FIELD_PREP(GPADC_CTRL_REG2_SAMP_WIDTH_MASK, t.samp - 1U) |
                 PBL_FIELD_PREP(GPADC_CTRL_REG2_CONV_WIDTH_MASK, t.conv - 1U),
             prv_reg(gpadc, GPADC_CTRL_REG2_OFFSET));

  return 0;
}

static int32_t prv_raw_to_uv(const struct pbl_adc_sf32lb_gpadc_state *st, int32_t raw) {
  return st->uv_lo + (int32_t)((int64_t)(raw - st->raw_lo) * (st->uv_hi - st->uv_lo) /
                               (st->raw_hi - st->raw_lo));
}

static int prv_read(const struct pbl_adc *adc, uint32_t channel, int32_t *microvolt) {
  const struct pbl_adc_sf32lb_gpadc *gpadc = prv_gpadc(adc);
  const uintptr_t irq = prv_reg(gpadc, GPADC_IRQ_OFFSET);
  int32_t raw;
  int ret;

  uint32_t rdata;

  ret = prv_set_timing(gpadc);
  if (ret != 0) {
    return ret;
  }

  // Each channel converts in the slot of its number
  pbl_writel(PBL_FIELD_PREP(GPADC_SLOT_PCHNL_MASK, channel) | GPADC_SLOT_EN,
             prv_reg(gpadc, GPADC_SLOT_OFFSET(channel)));

  prv_power(gpadc, true);

  pbl_writel(GPADC_IRQ_ICR, irq);
  pbl_modifyl(0U, GPADC_CTRL_REG_ADC_START, prv_reg(gpadc, GPADC_CTRL_REG_OFFSET));
  ret = PBL_POLL_BUSY_US((pbl_readl(irq) & GPADC_IRQ_IRSR) != 0U, 1U, CONVERT_US);
  pbl_writel(GPADC_IRQ_ICR, irq);

  rdata = pbl_readl(prv_reg(gpadc, GPADC_RDATA_OFFSET(channel / 2U)));
  raw = (int32_t)((channel % 2U) != 0U ? PBL_FIELD_GET(GPADC_RDATA_ODD_MASK, rdata)
                                       : PBL_FIELD_GET(GPADC_RDATA_EVEN_MASK, rdata));

  prv_power(gpadc, false);
  pbl_writel(0U, prv_reg(gpadc, GPADC_SLOT_OFFSET(channel)));

  if (ret != 0) {
    return ret;
  }

  *microvolt = prv_raw_to_uv(gpadc->state, raw);

#ifdef CONFIG_SOC_SF32LB52
  if (channel == VBAT_CHANNEL) {
    *microvolt = (int32_t)((int64_t)*microvolt * gpadc->state->vbat_uv / gpadc->state->vbat_ch_uv);
  }
#endif

  return 0;
}

// Two points and the battery measured at the factory, packed in the eFuse as the vendor does
static int prv_load_calibration(const struct pbl_adc_sf32lb_gpadc *gpadc) {
  struct pbl_adc_sf32lb_gpadc_state *st = gpadc->state;
  uint8_t d[CAL_SIZE];
  int32_t raw_lo, mv_lo, raw_hi, mv_hi, raw_vbat, mv_vbat;
  int ret;

  if (!pbl_nvmem_cell_is_connected(&gpadc->cal)) {
    return -ENOENT;
  }

  ret = pbl_nvmem_cell_read(&gpadc->cal, d, sizeof(d));
  if (ret != 0) {
    return ret;
  }

  raw_lo = (int32_t)d[0] | ((int32_t)(d[1] & 0xfU) << 8);
  mv_lo = ((int32_t)(d[1] >> 4) | ((int32_t)(d[2] & 0x1U) << 4)) * CAL_MV;
  raw_hi = (int32_t)(d[2] >> 1) | ((int32_t)(d[3] & 0x1fU) << 7);
  mv_hi = ((int32_t)(d[3] >> 5) | ((int32_t)(d[4] & 0x3U) << 3)) * CAL_MV;

  raw_vbat = (int32_t)(d[4] >> 2) | ((int32_t)(d[5] & 0x3fU) << 6);
  mv_vbat = ((int32_t)(d[5] >> 6) | ((int32_t)(d[6] & 0xfU) << 2)) * CAL_MV;

  if (raw_lo == 0 || mv_lo == 0 || raw_hi <= raw_lo || mv_hi <= mv_lo) {
    return -ENODATA;
  }

  *st = (struct pbl_adc_sf32lb_gpadc_state){
    .raw_lo = raw_lo,
    .uv_lo = mv_lo * 1000,
    .raw_hi = raw_hi,
    .uv_hi = mv_hi * 1000,
    .vbat_uv = NOMINAL_VBAT_UV,
    .vbat_ch_uv = NOMINAL_VBAT_CH_UV,
  };

  if (raw_vbat > raw_lo && mv_vbat != 0) {
    st->vbat_uv = mv_vbat * 1000;
    st->vbat_ch_uv = prv_raw_to_uv(st, raw_vbat);
  }

  return 0;
}

#ifdef CONFIG_SOC_SF32LB52
// The lettered parts trim the LDO of the reference too
static int prv_load_ldo_ref(const struct pbl_adc_sf32lb_gpadc *gpadc) {
  const uint32_t rev = PBL_FIELD_GET(HPSYS_CFG_IDR_REVID_MASK,
                                     pbl_readl(gpadc->cfg + SF32LB52_HPSYS_CFG_IDR_OFFSET));
  uint8_t trim;
  int ret;

  if (!pbl_nvmem_cell_is_connected(&gpadc->ldo_ref) ||
      (rev != HPSYS_CFG_IDR_REVID_A4 && rev != HPSYS_CFG_IDR_REVID_B4)) {
    return 0;
  }

  ret = pbl_nvmem_cell_read(&gpadc->ldo_ref, &trim, sizeof(trim));
  if (ret != 0) {
    return ret;
  }

  if ((trim & LDO_REF_VALID) != 0U) {
    pbl_modifyl(GPADC_ADC_CFG_REG1_ANAU_GPADC_LDOVREF_SEL_MASK,
                PBL_FIELD_PREP(GPADC_ADC_CFG_REG1_ANAU_GPADC_LDOVREF_SEL_MASK,
                               PBL_FIELD_GET(LDO_REF_SEL_MASK, trim)),
                prv_reg(gpadc, GPADC_CFG_REG1_OFFSET));
  }

  return 0;
}
#endif

static int prv_init(const struct pbl_adc *adc) {
  const struct pbl_adc_sf32lb_gpadc *gpadc = prv_gpadc(adc);
  int ret;

  ret = pbl_clk_enable(&gpadc->clk);
  if (ret != 0) {
    return ret;
  }

  ret = prv_load_calibration(gpadc);
  if (ret != 0) {
    PBL_LOG_WRN("No factory calibration (%d), nominal transfer", ret);
    *gpadc->state = (struct pbl_adc_sf32lb_gpadc_state){
      .raw_lo = NOMINAL_RAW_LO,
      .uv_lo = NOMINAL_UV_LO,
      .raw_hi = NOMINAL_RAW_HI,
      .uv_hi = NOMINAL_UV_HI,
      .vbat_uv = NOMINAL_VBAT_UV,
      .vbat_ch_uv = NOMINAL_VBAT_CH_UV,
    };
  }

  pbl_modifyl(
      GPADC_CFG_REG1_VSP_MASK | GPADC_CFG_REG1_EN_V18,
      GPADC_CFG_REG1_SE | GPADC_CFG_REG1_MUTE | PBL_FIELD_PREP(GPADC_CFG_REG1_VSP_MASK, VSP_3V3),
      prv_reg(gpadc, GPADC_CFG_REG1_OFFSET));

  pbl_modifyl(
      GPADC_CTRL_REG_GPIO_TRIG_EN | GPADC_CTRL_REG_TIMER_TRIG_EN | GPADC_CTRL_REG_INIT_TIME_MASK,
      PBL_FIELD_PREP(GPADC_CTRL_REG_INIT_TIME_MASK, INIT_TIME),
      prv_reg(gpadc, GPADC_CTRL_REG_OFFSET));
#ifdef CONFIG_SOC_SF32LB57
  pbl_modifyl(0U, GPADC_CTRL_REG_UNSIGNED_RSLT, prv_reg(gpadc, GPADC_CTRL_REG_OFFSET));
#else
  pbl_modifyl(GPADC_ADC_CFG_REG1_ANAU_GPADC_CMM_MASK,
              PBL_FIELD_PREP(GPADC_ADC_CFG_REG1_ANAU_GPADC_CMM_MASK, CMM_3V3),
              prv_reg(gpadc, GPADC_CFG_REG1_OFFSET));

  ret = prv_load_ldo_ref(gpadc);
  if (ret != 0) {
    PBL_LOG_WRN("Reference trim read failed (%d)", ret);
  }
#endif

  for (uint32_t slot = 0U; slot < NUM_SLOTS; slot++) {
    pbl_writel(0U, prv_reg(gpadc, GPADC_SLOT_OFFSET(slot)));
  }

  // The reference runs from the HPSYS bandgap
  pbl_modifyl(0U, HPSYS_CFG_ANAU_CR_EN_BG, gpadc->cfg + ANAU_CR_OFFSET);

  return 0;
}

const struct pbl_adc_ops pbl_adc_sf32lb_gpadc_ops = {
  .init = prv_init,
  .read = prv_read,
};

#include PBL_DT_INSTANCES(sifli_sf32lb52_gpadc)
#include PBL_DT_INSTANCES(sifli_sf32lb57_gpadc)
