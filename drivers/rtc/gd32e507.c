/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/rtc/driver.h>
#include <pbl/drivers/rtc/gd32e507.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#include <hardware/gd32e50x_rtc.h>

// A write and the first synchronization take a few cycles of the RTC clock
#define SYNC_TIMEOUT_US 100000U

// Writers that may take turns before one finds the last write over
#define WRITE_TRIES 4U

// The alarm flag rises a cycle of the RTC clock before the counter reads its time: that cycle,
// the one that brings the counter to the bus, and as many of margin
#define ALARM_LEAD_CYCLES 4U

static const struct pbl_rtc_gd32e507 *prv_rtc(const struct pbl_rtc *dev) {
  return PBL_CONTAINER_OF(dev, const struct pbl_rtc_gd32e507, rtc);
}

static inline uint32_t prv_read(const struct pbl_rtc_gd32e507 *rtc, uint32_t offset) {
  return pbl_readl(rtc->base + offset);
}

static inline void prv_write(const struct pbl_rtc_gd32e507 *rtc, uint32_t offset, uint32_t val) {
  pbl_writel(val, rtc->base + offset);
}

// A register in two halves, read until the low one did not carry into the high one
static uint32_t prv_read_pair(const struct pbl_rtc_gd32e507 *rtc, uint32_t high) {
  uint32_t hi = prv_read(rtc, high);
  uint32_t lo;

  for (;;) {
    uint32_t next_hi;

    lo = prv_read(rtc, high + 4U);
    next_hi = prv_read(rtc, high);
    if (hi == next_hi) {
      return (hi << 16) | (lo & UINT16_MAX);
    }

    hi = next_hi;
  }
}

static uint32_t prv_counter(const struct pbl_rtc_gd32e507 *rtc) {
  return prv_read_pair(rtc, GD32E50X_RTC_CNTH_OFFSET);
}

static int prv_wait_written(const struct pbl_rtc_gd32e507 *rtc) {
  return PBL_POLL_BUSY_US((prv_read(rtc, GD32E50X_RTC_CTL_OFFSET) & RTC_CTL_LWOFF) != 0U, 10U,
                          SYNC_TIMEOUT_US);
}

// No register takes a write while the last one is in flight. Returns with interrupts locked
// once it is over, for the caller to write and unlock.
static int prv_write_begin(const struct pbl_rtc_gd32e507 *rtc) {
  for (uint32_t i = 0U; i < WRITE_TRIES; i++) {
    int ret = prv_wait_written(rtc);

    if (ret != 0) {
      return ret;
    }

    pbl_irq_lock();
    if ((prv_read(rtc, GD32E50X_RTC_CTL_OFFSET) & RTC_CTL_LWOFF) != 0U) {
      return 0;
    }
    pbl_irq_unlock();
  }

  return -EBUSY;
}

static int prv_write_reg(const struct pbl_rtc_gd32e507 *rtc, uint32_t offset, uint32_t val) {
  int ret;

  ret = prv_write_begin(rtc);
  if (ret != 0) {
    return ret;
  }

  prv_write(rtc, offset, val);
  pbl_irq_unlock();

  return 0;
}

// The prescaler, the counter and the alarm are written in configuration mode, and take the
// value on leaving it. Called between prv_write_begin() and pbl_irq_unlock().
static void prv_write_pair_locked(const struct pbl_rtc_gd32e507 *rtc, uint32_t high, uint32_t val) {
  prv_write(rtc, GD32E50X_RTC_CTL_OFFSET, RTC_CTL_FLAGS_MASK | RTC_CTL_CMF);
  prv_write(rtc, high, val >> 16);
  prv_write(rtc, high + 4U, val & UINT16_MAX);
  prv_write(rtc, GD32E50X_RTC_CTL_OFFSET, RTC_CTL_FLAGS_MASK);
}

static int prv_write_pair(const struct pbl_rtc_gd32e507 *rtc, uint32_t high, uint32_t val) {
  int ret;

  ret = prv_write_begin(rtc);
  if (ret != 0) {
    return ret;
  }

  prv_write_pair_locked(rtc, high, val);
  pbl_irq_unlock();

  return prv_wait_written(rtc);
}

// The flags clear on a zero, and keep on a one
static int prv_clear_alarm_flag(const struct pbl_rtc_gd32e507 *rtc) {
  return prv_write_reg(rtc, GD32E50X_RTC_CTL_OFFSET, RTC_CTL_FLAGS_MASK & ~RTC_CTL_ALRMIF);
}

static bool prv_armed(const struct pbl_rtc_gd32e507 *rtc) {
  return (prv_read(rtc, GD32E50X_RTC_INTEN_OFFSET) & RTC_INTEN_ALRMIE) != 0U;
}

static int prv_disarm(const struct pbl_rtc_gd32e507 *rtc) {
  int ret;

  ret = prv_write_reg(rtc, GD32E50X_RTC_INTEN_OFFSET, 0U);
  if (ret != 0) {
    return ret;
  }

  return prv_clear_alarm_flag(rtc);
}

static int prv_get_time(const struct pbl_rtc *dev, time_t *t) {
  if (t == nullptr) {
    return -EINVAL;
  }

  *t = (time_t)prv_counter(prv_rtc(dev));

  return 0;
}

static void prv_get_range(const struct pbl_rtc *dev, time_t *min, time_t *max) {
  *min = 0;
  *max = (time_t)UINT32_MAX;
}

static int prv_set_time(const struct pbl_rtc *dev, time_t t) {
  const struct pbl_rtc_gd32e507 *rtc = prv_rtc(dev);
  int ret;

  ret = prv_write_pair(rtc, GD32E50X_RTC_CNTH_OFFSET, (uint32_t)t);
  if (ret != 0) {
    return ret;
  }

  // The alarm compares for equality: the handler fires one the time went past
  if (prv_armed(rtc) && (uint32_t)t >= rtc->state->alarm) {
    pbl_irq_set_pending(rtc->irq);
  }

  return 0;
}

static int prv_set_alarm(const struct pbl_rtc *dev, time_t t, pbl_rtc_alarm_callback_t cb,
                         void *user_data) {
  const struct pbl_rtc_gd32e507 *rtc = prv_rtc(dev);
  struct pbl_rtc_gd32e507_state *st = rtc->state;
  int ret;

  if (t > (time_t)UINT32_MAX) {
    return -ERANGE;
  }

  if (t <= 0 || prv_counter(rtc) >= (uint32_t)t) {
    return -EINVAL;
  }

  ret = prv_disarm(rtc);
  if (ret != 0) {
    return ret;
  }

  // The alarm compares for the whole second, and rises at its end. The state changes with it:
  // the handler tells a flag of the alarm before from the time of this one.
  ret = prv_write_begin(rtc);
  if (ret != 0) {
    return ret;
  }

  prv_write_pair_locked(rtc, GD32E50X_RTC_ALRMH_OFFSET, (uint32_t)t - 1U);
  st->alarm = (uint32_t)t;
  st->alarm_cb = cb;
  st->alarm_user_data = user_data;
  pbl_irq_unlock();

  ret = prv_write_reg(rtc, GD32E50X_RTC_INTEN_OFFSET, RTC_INTEN_ALRMIE);
  if (ret != 0) {
    return ret;
  }

  ret = prv_wait_written(rtc);
  if (ret != 0) {
    return ret;
  }

  // The handler fires an alarm whose time came meanwhile
  if (prv_counter(rtc) >= (uint32_t)t) {
    pbl_irq_set_pending(rtc->irq);
  }

  return 0;
}

static int prv_cancel_alarm(const struct pbl_rtc *dev) {
  return prv_disarm(prv_rtc(dev));
}

void pbl_rtc_gd32e507_isr(const struct pbl_rtc_gd32e507 *rtc) {
  struct pbl_rtc_gd32e507_state *st = rtc->state;
  pbl_rtc_alarm_callback_t cb = nullptr;
  void *user_data = nullptr;
  bool flag;
  bool due;
  int ret;

  if (!prv_armed(rtc)) {
    return;
  }

  flag = (prv_read(rtc, GD32E50X_RTC_CTL_OFFSET) & RTC_CTL_ALRMIF) != 0U;
  if (flag && prv_counter(rtc) + 1U == st->alarm) {
    (void)PBL_POLL_BUSY_US(prv_counter(rtc) >= st->alarm, 0U, st->alarm_lead_us);
  }

  // Without a write the interrupt cannot be acknowledged
  ret = prv_write_begin(rtc);
  if (ret != 0) {
    pbl_irq_disable(rtc->irq);
    return;
  }

  due = prv_armed(rtc) && prv_counter(rtc) >= st->alarm;
  if (due) {
    prv_write(rtc, GD32E50X_RTC_INTEN_OFFSET, 0U);
    cb = st->alarm_cb;
    user_data = st->alarm_user_data;
  }
  pbl_irq_unlock();

  // A flag before the time of the alarm is one of the alarm it replaced
  if (due || flag) {
    ret = prv_clear_alarm_flag(rtc);
    if (ret != 0) {
      pbl_irq_disable(rtc->irq);
      return;
    }
  }

  if (cb != nullptr) {
    cb(&rtc->rtc, user_data);
  }
}

// The prescaler does not read back, and its write restarts the second: it is written while the
// counter is at zero, where no time is lost, and kept after. The divider it reloads counts down
// from it, and one above it tells of another prescaler.
static bool prv_needs_prescaler(const struct pbl_rtc_gd32e507 *rtc, uint32_t hz) {
  return prv_counter(rtc) == 0U || prv_read_pair(rtc, GD32E50X_RTC_DIVH_OFFSET) > hz - 1U;
}

int pbl_rtc_gd32e507_init(const struct pbl_device *dev) {
  const struct pbl_rtc_gd32e507 *rtc =
      PBL_CONTAINER_OF(dev, const struct pbl_rtc_gd32e507, rtc.dev);
  uint64_t rate_mhz;
  uint32_t hz;
  int ret;

  ret = pbl_clk_enable(&rtc->bkp_clk);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&rtc->clk);
  if (ret == 0) {
    ret = pbl_clk_get_rate(&rtc->clk, &rate_mhz);
  }
  if (ret != 0) {
    return ret;
  }

  hz = (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ);
  if (hz < 2U || hz - 1U > RTC_PSC_MAX) {
    return -EINVAL;
  }

  // The registers read once they synchronized with the counter, which kept running
  prv_write(rtc, GD32E50X_RTC_CTL_OFFSET, RTC_CTL_FLAGS_MASK & ~RTC_CTL_RSYNF);
  ret = PBL_POLL_BUSY_US((prv_read(rtc, GD32E50X_RTC_CTL_OFFSET) & RTC_CTL_RSYNF) != 0U, 10U,
                         SYNC_TIMEOUT_US);
  if (ret != 0) {
    return ret;
  }

  ret = prv_disarm(rtc);
  if (ret != 0) {
    return ret;
  }

  if (prv_needs_prescaler(rtc, hz)) {
    ret = prv_write_pair(rtc, GD32E50X_RTC_PSCH_OFFSET, hz - 1U);
    if (ret != 0) {
      return ret;
    }
  }

  rtc->state->alarm_lead_us = PBL_DIV_ROUND_UP(ALARM_LEAD_CYCLES * PBL_USEC_PER_SEC, hz);

  pbl_irq_enable(rtc->irq);

  return 0;
}

const struct pbl_rtc_ops pbl_rtc_gd32e507_ops = {
  .get_time = prv_get_time,
  .set_time = prv_set_time,
  .get_range = prv_get_range,
  .set_alarm = prv_set_alarm,
  .cancel_alarm = prv_cancel_alarm,
};

#include PBL_DT_INSTANCES(gd_gd32e507_rtc)
