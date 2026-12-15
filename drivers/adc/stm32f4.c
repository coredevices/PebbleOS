/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/adc/stm32f4.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <hardware/stm32f4_adc.h>

// The internal inputs of ADC1, the temperature sensor and VREFINT, VBAT left off
#define CHANNEL_INTERNAL_FIRST 16U

#define FULL_SCALE 4095U

// Power-up of the ADC, then the start-up of the temperature sensor and VREFINT
#define STAB_US     3U
#define INTERNAL_US 10U

// A conversion at the longest sampling time and the slowest clock takes 820 us
#define TIMEOUT_US 1000U

// The clock of the analog part is the bus clock divided by 2, 4, 6 or 8
static const uint8_t s_dividers[] = {2U, 4U, 6U, 8U};

static const struct pbl_adc_stm32f4 *prv_adc(const struct pbl_adc *adc) {
  return PBL_CONTAINER_OF(adc, const struct pbl_adc_stm32f4, adc);
}

static inline uint32_t prv_getreg(const struct pbl_adc_stm32f4 *adc, uint32_t offset) {
  return pbl_readl(adc->base + offset);
}

static inline void prv_putreg(const struct pbl_adc_stm32f4 *adc, uint32_t offset, uint32_t value) {
  pbl_writel(value, adc->base + offset);
}

static int prv_clk_enable(const struct pbl_adc_stm32f4 *adc) {
  int ret;

  ret = pbl_clk_enable(&adc->common_clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&adc->clk);
  if (ret != 0) {
    (void)pbl_clk_disable(&adc->common_clk);
  }

  return ret;
}

static void prv_clk_disable(const struct pbl_adc_stm32f4 *adc) {
  (void)pbl_clk_disable(&adc->clk);
  (void)pbl_clk_disable(&adc->common_clk);
}

// One conversion at the longest sampling time, 480 cycles, which the internal channels need
static int prv_convert(const struct pbl_adc_stm32f4 *adc, uint32_t channel, uint32_t *raw) {
  const bool internal = channel >= CHANNEL_INTERNAL_FIRST;
  const uint32_t smpr = (channel < 10U) ? STM32F4_ADC_SMPR2_OFFSET : STM32F4_ADC_SMPR1_OFFSET;
  const uint32_t shift = (channel % 10U) * ADC_SMPR_SMP_BITS;
  int ret;

  // Only ADC1 has internal channels, so only it changes the common registers once running
  if (internal) {
    pbl_modifyl(ADC_CCR_VBATE, ADC_CCR_TSVREFE, adc->block + STM32F4_ADC_CCR_OFFSET);
  }

  pbl_modifyl(PBL_GENMASK(shift + ADC_SMPR_SMP_BITS - 1U, shift), ADC_SMPR_SMP_MAX << shift,
              adc->base + smpr);
  prv_putreg(adc, STM32F4_ADC_CR1_OFFSET, 0U);
  prv_putreg(adc, STM32F4_ADC_SQR1_OFFSET, 0U);
  prv_putreg(adc, STM32F4_ADC_SQR3_OFFSET, PBL_FIELD_PREP(ADC_SQR3_SQ1_MASK, channel));
  prv_putreg(adc, STM32F4_ADC_CR2_OFFSET, ADC_CR2_ADON);
  pbl_busy_wait_us(internal ? INTERNAL_US : STAB_US);

  prv_putreg(adc, STM32F4_ADC_SR_OFFSET, 0U);
  prv_putreg(adc, STM32F4_ADC_CR2_OFFSET, ADC_CR2_ADON | ADC_CR2_SWSTART);
  ret =
      PBL_POLL_BUSY_US((prv_getreg(adc, STM32F4_ADC_SR_OFFSET) & ADC_SR_EOC) != 0U, 1U, TIMEOUT_US);
  if (ret == 0) {
    *raw = PBL_FIELD_GET(ADC_DR_DATA_MASK, prv_getreg(adc, STM32F4_ADC_DR_OFFSET));
  }
  prv_putreg(adc, STM32F4_ADC_CR2_OFFSET, 0U);

  if (internal) {
    pbl_modifyl(ADC_CCR_TSVREFE, 0U, adc->block + STM32F4_ADC_CCR_OFFSET);
  }

  return ret;
}

static int prv_read(const struct pbl_adc *dev, uint32_t channel, int32_t *microvolt) {
  const struct pbl_adc_stm32f4 *adc = prv_adc(dev);
  uint32_t raw = 0U;
  int ret;

  ret = prv_clk_enable(adc);
  if (ret != 0) {
    return ret;
  }

  ret = prv_convert(adc, channel, &raw);
  prv_clk_disable(adc);
  if (ret != 0) {
    return ret;
  }

  *microvolt = (int32_t)(((uint64_t)raw * adc->vref_uv) / FULL_SCALE);

  return 0;
}

static int prv_init(const struct pbl_adc *dev) {
  const struct pbl_adc_stm32f4 *adc = prv_adc(dev);
  uint64_t rate_mhz;
  uint32_t rate_hz;
  size_t i;
  int ret;

  if (adc->vref_uv == 0U || adc->max_hz == 0U) {
    return -EINVAL;
  }

  ret = pbl_clk_get_rate(&adc->common_clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  rate_hz = (uint32_t)(rate_mhz / 1000U);
  for (i = 0U; i < PBL_ARRAY_SIZE(s_dividers); i++) {
    if (rate_hz / s_dividers[i] <= adc->max_hz) {
      break;
    }
  }
  if (i == PBL_ARRAY_SIZE(s_dividers)) {
    return -EINVAL;
  }

  ret = pbl_pinctrl_select_state(&adc->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = prv_clk_enable(adc);
  if (ret != 0) {
    return ret;
  }

  pbl_modifyl(ADC_CCR_ADCPRE_MASK, PBL_FIELD_PREP(ADC_CCR_ADCPRE_MASK, i),
              adc->block + STM32F4_ADC_CCR_OFFSET);
  prv_putreg(adc, STM32F4_ADC_CR2_OFFSET, 0U);
  prv_clk_disable(adc);

  return 0;
}

const struct pbl_adc_ops pbl_adc_stm32f4_ops = {
  .init = prv_init,
  .read = prv_read,
};

#include PBL_DT_INSTANCES(st_stm32f4_adc)
