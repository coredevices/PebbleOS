/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/drivers/rtc/rp2350.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/rp2350_powman.h>
#include <hardware/rp2350_reg.h>

#define POWMAN_TIMEOUT_US      10000U
#define POWMAN_MILLIHZ_PER_KHZ (1000ULL * PBL_MILLIHZ_PER_HZ)
#define POWMAN_FRAC_SCALE      65536ULL

// The timer counts milliseconds from the epoch in 64 bits.
#define TIME_MAX ((time_t)(UINT64_MAX / PBL_MSEC_PER_SEC))

static const struct pbl_rtc_rp2350 *prv_rtc(const struct pbl_rtc *dev) {
  return PBL_CONTAINER_OF(dev, const struct pbl_rtc_rp2350, rtc);
}

static inline uint32_t prv_read(const struct pbl_rtc_rp2350 *rtc, uint32_t offset) {
  return pbl_readl(rtc->base + offset);
}

static inline void prv_write(const struct pbl_rtc_rp2350 *rtc, uint32_t offset, uint32_t val) {
  pbl_writel(RP2350_POWMAN_PASSWORD | (val & RP2350_POWMAN_VALUE_MASK), rtc->base + offset);
}

static inline void prv_set(const struct pbl_rtc_rp2350 *rtc, uint32_t offset, uint32_t bits) {
  pbl_writel(RP2350_POWMAN_PASSWORD | (bits & RP2350_POWMAN_VALUE_MASK),
             rtc->base + RP2350_REG_ALIAS_SET + offset);
}

static inline void prv_clr(const struct pbl_rtc_rp2350 *rtc, uint32_t offset, uint32_t bits) {
  pbl_writel(RP2350_POWMAN_PASSWORD | (bits & RP2350_POWMAN_VALUE_MASK),
             rtc->base + RP2350_REG_ALIAS_CLR + offset);
}

// POWMAN writes carry a 16-bit password in [31:16], so 64-bit values span four 16-bit registers
// laid out high-word first (63..48 at +0x00 down to 15..0 at +0x0c).
static void prv_write_u64(const struct pbl_rtc_rp2350 *rtc, uint32_t offset, uint64_t val) {
  for (uint32_t i = 0U; i < 4U; i++) {
    prv_write(rtc, offset + ((3U - i) * 4U), (uint32_t)(val >> (i * 16U)));
  }
}

static uint64_t prv_read_ms(const struct pbl_rtc_rp2350 *rtc) {
  uint32_t hi = prv_read(rtc, RP2350_POWMAN_READ_TIME_UPPER_OFFSET);
  uint32_t lo;

  for (;;) {
    lo = prv_read(rtc, RP2350_POWMAN_READ_TIME_LOWER_OFFSET);
    uint32_t next_hi = prv_read(rtc, RP2350_POWMAN_READ_TIME_UPPER_OFFSET);
    if (hi == next_hi) {
      return ((uint64_t)hi << 32) | lo;
    }
    hi = next_hi;
  }
}

static int prv_get_time(const struct pbl_rtc *dev, time_t *t) {
  if (t == nullptr) {
    return -EINVAL;
  }

  *t = (time_t)(prv_read_ms(prv_rtc(dev)) / (uint64_t)PBL_MSEC_PER_SEC);
  return 0;
}

static void prv_get_range(const struct pbl_rtc *dev, time_t *min, time_t *max) {
  *min = 0;
  *max = TIME_MAX;
}

static int prv_set_time(const struct pbl_rtc *dev, time_t t) {
  const struct pbl_rtc_rp2350 *rtc = prv_rtc(dev);
  uint64_t ms;
  bool running;

  ms = (uint64_t)t * (uint64_t)PBL_MSEC_PER_SEC;

  pbl_irq_lock();
  running = (prv_read(rtc, RP2350_POWMAN_TIMER_OFFSET) & RP2350_POWMAN_TIMER_RUN) != 0U;
  if (running) {
    prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_RUN);
  }
  prv_write_u64(rtc, RP2350_POWMAN_SET_TIME_OFFSET, ms);
  if (running) {
    prv_set(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_RUN);
  }
  pbl_irq_unlock();

  return 0;
}

static int prv_set_alarm(const struct pbl_rtc *dev, time_t t, pbl_rtc_alarm_callback_t cb,
                         void *user_data) {
  const struct pbl_rtc_rp2350 *rtc = prv_rtc(dev);
  time_t now;
  uint64_t ms;

  if (t < 0) {
    return -EINVAL;
  }

  ms = (uint64_t)t * (uint64_t)PBL_MSEC_PER_SEC;

  pbl_irq_lock();
  now = (time_t)(prv_read_ms(rtc) / (uint64_t)PBL_MSEC_PER_SEC);
  if (t <= now) {
    pbl_irq_unlock();
    return -EINVAL;
  }

  prv_clr(rtc, RP2350_POWMAN_INTE_OFFSET, RP2350_POWMAN_INT_TIMER);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM_ENAB);
  rtc->state->alarm_cb = cb;
  rtc->state->alarm_user_data = user_data;
  prv_write_u64(rtc, RP2350_POWMAN_ALARM_TIME_OFFSET, ms);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM);
  prv_set(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM_ENAB);
  prv_set(rtc, RP2350_POWMAN_INTE_OFFSET, RP2350_POWMAN_INT_TIMER);
  pbl_irq_unlock();

  return 0;
}

static int prv_cancel_alarm(const struct pbl_rtc *dev) {
  const struct pbl_rtc_rp2350 *rtc = prv_rtc(dev);

  pbl_irq_lock();
  prv_clr(rtc, RP2350_POWMAN_INTE_OFFSET, RP2350_POWMAN_INT_TIMER);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM_ENAB);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM);
  rtc->state->alarm_cb = nullptr;
  rtc->state->alarm_user_data = nullptr;
  pbl_irq_unlock();

  return 0;
}

void pbl_rtc_rp2350_isr(const struct pbl_rtc_rp2350 *rtc) {
  pbl_rtc_alarm_callback_t cb;
  void *user_data;

  if ((prv_read(rtc, RP2350_POWMAN_INTS_OFFSET) & RP2350_POWMAN_INT_TIMER) == 0U) {
    return;
  }

  prv_clr(rtc, RP2350_POWMAN_INTE_OFFSET, RP2350_POWMAN_INT_TIMER);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM_ENAB);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM);
  (void)prv_read(rtc, RP2350_POWMAN_INTS_OFFSET);

  cb = rtc->state->alarm_cb;
  user_data = rtc->state->alarm_user_data;
  rtc->state->alarm_cb = nullptr;
  rtc->state->alarm_user_data = nullptr;

  if (cb != nullptr) {
    cb(&rtc->rtc, user_data);
  }
}

int pbl_rtc_rp2350_init(const struct pbl_device *dev) {
  const struct pbl_rtc_rp2350 *rtc = PBL_CONTAINER_OF(dev, const struct pbl_rtc_rp2350, rtc.dev);
  uint64_t rate_mhz;
  uint32_t khz;
  uint32_t frac;
  uint32_t timer;
  int ret;

  ret = pbl_clk_enable(&rtc->clk);
  if (ret == 0) {
    ret = pbl_clk_get_rate(&rtc->clk, &rate_mhz);
  }
  if (ret != 0) {
    return ret;
  }

  khz = (uint32_t)(rate_mhz / POWMAN_MILLIHZ_PER_KHZ);
  frac = (uint32_t)(((rate_mhz % POWMAN_MILLIHZ_PER_KHZ) * POWMAN_FRAC_SCALE) /
                    POWMAN_MILLIHZ_PER_KHZ);
  if (khz == 0U || khz > UINT16_MAX) {
    return -EINVAL;
  }

  prv_clr(rtc, RP2350_POWMAN_INTE_OFFSET, RP2350_POWMAN_INT_TIMER);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM_ENAB);
  prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_ALARM);
  pbl_irq_enable(rtc->irq);

  timer = prv_read(rtc, RP2350_POWMAN_TIMER_OFFSET);
  if ((timer & (RP2350_POWMAN_TIMER_RUN | RP2350_POWMAN_TIMER_USING_XOSC)) !=
      (RP2350_POWMAN_TIMER_RUN | RP2350_POWMAN_TIMER_USING_XOSC)) {
    prv_clr(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_RUN);
    prv_write(rtc, RP2350_POWMAN_XOSC_FREQ_KHZ_INT_OFFSET, khz);
    prv_write(rtc, RP2350_POWMAN_XOSC_FREQ_KHZ_FRAC_OFFSET, frac);
    prv_set(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_USE_XOSC);
    prv_set(rtc, RP2350_POWMAN_TIMER_OFFSET, RP2350_POWMAN_TIMER_RUN);
    return PBL_POLL_BUSY_US(
        (prv_read(rtc, RP2350_POWMAN_TIMER_OFFSET) & RP2350_POWMAN_TIMER_USING_XOSC) != 0U, 1U,
        POWMAN_TIMEOUT_US);
  }

  return 0;
}

const struct pbl_rtc_ops pbl_rtc_rp2350_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
  .set_alarm = prv_set_alarm,
  .cancel_alarm = prv_cancel_alarm,
};

#include PBL_DT_INSTANCES(raspberrypi_rp2350_rtc_rtc)
