/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/timer/pac55xx_gptimer.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#define GPT_CTL_OFFSET 0x0U
#define GPT_CTR_OFFSET 0x4U

#define GPT_CTL_EN       PBL_BIT(0)
#define GPT_CTL_IF       PBL_BIT(2)
#define GPT_CTL_DIV_MASK PBL_GENMASK(6, 3)
#define GPT_CTL_CDV_MASK PBL_GENMASK(31, 8)

#define GPT_TOP     PBL_GENMASK(23, 0)
#define GPT_DIV_MAX 15U

// Fast enough for the tick, slow enough to wrap every second or more
#define GPT_MAX_MHZ (16000000ULL * PBL_MILLIHZ_PER_HZ)

static uint32_t prv_read(const struct pbl_clocksource *cs) {
  const struct pbl_timer_pac55xx_gptimer *gpt =
      PBL_CONTAINER_OF(cs, const struct pbl_timer_pac55xx_gptimer, cs);

  return GPT_TOP - (pbl_readl(gpt->base + GPT_CTR_OFFSET) & GPT_TOP);
}

const struct pbl_clocksource_ops pbl_timer_pac55xx_gptimer_ops = {
  .read = prv_read,
};

int pbl_timer_pac55xx_gptimer_init(const struct pbl_device *dev) {
  const struct pbl_timer_pac55xx_gptimer *gpt =
      PBL_CONTAINER_OF(dev, const struct pbl_timer_pac55xx_gptimer, cs.dev);
  uint64_t rate_mhz;
  uint32_t div = 0U;
  int ret;

  ret = pbl_clk_init(&gpt->clk);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_clk_enable(&gpt->clk);
  if (ret != 0) {
    return ret;
  }
  ret = pbl_clk_get_rate(&gpt->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }
  if (rate_mhz == 0U) {
    return -EINVAL;
  }

  // The divider takes powers of two
  while ((rate_mhz >> div) > GPT_MAX_MHZ && div < GPT_DIV_MAX) {
    div++;
  }

  pbl_writel(0U, gpt->base + GPT_CTL_OFFSET);
  pbl_writel(PBL_FIELD_PREP(GPT_CTL_CDV_MASK, GPT_TOP) | PBL_FIELD_PREP(GPT_CTL_DIV_MASK, div) |
                 GPT_CTL_IF | GPT_CTL_EN,
             gpt->base + GPT_CTL_OFFSET);

  pbl_clocksource_set_mhz(&gpt->cs, rate_mhz >> div);

  return 0;
}

#include PBL_DT_INSTANCES(qorvo_pac55723_gptimer)
