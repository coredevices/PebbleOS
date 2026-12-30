/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/dac/driver.h>
#include <pbl/drivers/dac/stm32l5.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/stm32l5_dac.h>

// Above this AHB clock, the DAC needs its high frequency interface mode
#define HFSEL_MIN_HZ 80000000U

// Start-up of a channel once enabled, with its buffer
#define WAKEUP_US 8U

static const struct pbl_dac_stm32l5 *prv_dac(const struct pbl_dac *dac) {
  return PBL_CONTAINER_OF(dac, const struct pbl_dac_stm32l5, dac);
}

static uint32_t prv_shift(const struct pbl_dac_stm32l5 *dac) {
  return (dac->channel == 2U) ? DAC_CHANNEL_SHIFT : 0U;
}

// The two channels share the registers, each with its own lock
static void prv_modify(const struct pbl_dac_stm32l5 *dac, uint32_t offset, uint32_t clear,
                       uint32_t set) {
  pbl_irq_lock();
  pbl_modifyl(clear, set, dac->base + offset);
  pbl_irq_unlock();
}

static int prv_init(const struct pbl_dac *dev) {
  const struct pbl_dac_stm32l5 *dac = prv_dac(dev);
  const uint32_t shift = prv_shift(dac);
  struct pbl_clk bus;
  struct pbl_clk ahb;
  uint64_t rate_mhz;
  int ret;

  if (dac->vref_uv == 0U || (dac->channel != 1U && dac->channel != 2U)) {
    return -EINVAL;
  }

  // The AHB clock, which the bus clock of the DAC divides
  ret = pbl_clk_get_parent(&dac->clk, &bus);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_parent(&bus, &ahb);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&ahb, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&dac->clk);
  if (ret != 0) {
    return ret;
  }

  if (rate_mhz / 1000U > HFSEL_MIN_HZ) {
    prv_modify(dac, STM32L5_DAC_CR_OFFSET, 0U, DAC_CR_HFSEL);
  }
  prv_modify(dac, STM32L5_DAC_MCR_OFFSET, DAC_MCR_MODE1_MASK << shift,
             PBL_FIELD_PREP(DAC_MCR_MODE1_MASK, DAC_MCR_MODE_PIN_CHIP_BUFFERED) << shift);

  return 0;
}

static int prv_write(const struct pbl_dac *dev, uint32_t channel, int32_t microvolt) {
  const struct pbl_dac_stm32l5 *dac = prv_dac(dev);
  const uint32_t en = DAC_CR_EN1 << prv_shift(dac);
  uint32_t code;

  if (microvolt < 0 || (uint32_t)microvolt > dac->vref_uv) {
    return -ERANGE;
  }

  code = (uint32_t)((((uint64_t)microvolt * DAC_DHR12_MAX) + (dac->vref_uv / 2U)) / dac->vref_uv);
  pbl_writel(code, dac->base + ((dac->channel == 2U) ? STM32L5_DAC_DHR12R2_OFFSET
                                                     : STM32L5_DAC_DHR12R1_OFFSET));

  if ((pbl_readl(dac->base + STM32L5_DAC_CR_OFFSET) & en) == 0U) {
    prv_modify(dac, STM32L5_DAC_CR_OFFSET, 0U, en);
    pbl_busy_wait_us(WAKEUP_US);
  }

  return 0;
}

const struct pbl_dac_ops pbl_dac_stm32l5_ops = {
  .init = prv_init,
  .write = prv_write,
};

#include PBL_DT_INSTANCES(st_stm32_dac)
