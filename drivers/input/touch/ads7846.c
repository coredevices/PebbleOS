/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/input/touch/ads7846.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DECLARE(driver_touch, CONFIG_DRIVER_TOUCH_LOG_LEVEL);

// Control byte: 12 bits, differential, powered down after the conversion with the pen interrupt on
#define CTRL_START PBL_BIT(7)
#define CTRL_Y     (CTRL_START | (0x1U << 4))
#define CTRL_X     (CTRL_START | (0x5U << 4))

// The result follows the control byte by a clock, most significant bit first
#define RESULT_SHIFT 3U
#define RESULT_MAX   0xfffU

// The first conversion of an axis is taken while its drivers settle
#define SAMPLES 4U

#define POLL_MS 10U

static inline const struct pbl_touch_ads7846 *prv_from_touch(const struct pbl_touch *touch) {
  return PBL_CONTAINER_OF(touch, const struct pbl_touch_ads7846, touch);
}

static int prv_convert(const struct pbl_touch_ads7846 *ads, uint8_t ctrl, uint16_t *val) {
  const uint8_t tx[3] = {ctrl};
  uint8_t rx[3];
  struct pbl_spi_xfer xfer = {.tx_buf = tx, .rx_buf = rx, .len = sizeof(tx)};
  int ret;

  ret = pbl_spi_transfer(&ads->spi, &xfer, 1U);
  if (ret != 0) {
    return ret;
  }

  *val = (uint16_t)(((((uint16_t)rx[1] << 8) | rx[2]) >> RESULT_SHIFT) & RESULT_MAX);

  return 0;
}

static int prv_read_axis(const struct pbl_touch_ads7846 *ads, uint8_t ctrl, uint16_t *val) {
  uint32_t sum = 0U;
  uint16_t sample;
  int ret;

  ret = prv_convert(ads, ctrl, &sample);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < SAMPLES; i++) {
    ret = prv_convert(ads, ctrl, &sample);
    if (ret != 0) {
      return ret;
    }
    sum += sample;
  }

  *val = (uint16_t)(sum / SAMPLES);

  return 0;
}

static uint16_t prv_scale(uint16_t raw, uint16_t min, uint16_t max, uint16_t size) {
  uint32_t clamped = PBL_CLAMP(raw, min, max);

  return (uint16_t)(((clamped - min) * (size - 1U)) / (uint32_t)(max - min));
}

static void prv_work(struct pbl_work *work) {
  struct pbl_touch_ads7846_state *state =
      PBL_CONTAINER_OF(work, struct pbl_touch_ads7846_state, work.work);
  const struct pbl_touch_ads7846 *ads = state->ads;
  uint16_t x = 0U;
  uint16_t y = 0U;
  bool down;
  bool was_down;
  int ret = 0;

  pbl_touch_lock(&ads->touch);

  if (!state->enabled) {
    pbl_touch_unlock(&ads->touch);
    return;
  }

  // A pen lifted while converting leaves readings of a panel that floats
  down = pbl_gpio_get(&ads->pendown) > 0;
  if (down) {
    ret = prv_read_axis(ads, CTRL_X, &x);
    if (ret == 0) {
      ret = prv_read_axis(ads, CTRL_Y, &y);
    }
    down = ret == 0 && pbl_gpio_get(&ads->pendown) > 0;
  }

  was_down = state->down;
  state->down = down;
  if (down) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &state->work, PBL_MSEC(POLL_MS));
  }

  pbl_touch_unlock(&ads->touch);

  if (ret != 0) {
    PBL_LOG_ERR("Read failed (%d)", ret);
  }

  if (down) {
    pbl_touch_report(&ads->touch, true,
                     prv_scale(x, ads->x_min, ads->x_max, ads->touch.props.size_x),
                     prv_scale(y, ads->y_min, ads->y_max, ads->touch.props.size_y));
  } else if (was_down) {
    pbl_touch_report(&ads->touch, false, 0U, 0U);
  }
}

// The line also moves with each conversion: the work, already queued then, takes no notice
static void prv_irq_handler(void *arg) {
  const struct pbl_touch_ads7846 *ads = arg;

  (void)pbl_delayed_work_schedule(&pbl_sys_workq, &ads->state->work, PBL_NO_WAIT);
}

static int prv_init(const struct pbl_touch *touch) {
  const struct pbl_touch_ads7846 *ads = prv_from_touch(touch);
  struct pbl_touch_ads7846_state *state = ads->state;
  uint16_t val;
  int ret;

  state->ads = ads;
  pbl_delayed_work_init(&state->work, prv_work);

  ret = pbl_gpio_configure(&ads->pendown, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_spi_setup(&ads->spi);
  if (ret != 0) {
    return ret;
  }

  // Leaves the chip powered down, with its pen interrupt on
  ret = prv_convert(ads, CTRL_Y, &val);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_request(&ads->irq, prv_irq_handler, (void *)ads);
}

static int prv_enable(const struct pbl_touch *touch) {
  const struct pbl_touch_ads7846 *ads = prv_from_touch(touch);
  int ret;

  ads->state->enabled = true;

  ret = pbl_intc_enable(&ads->irq);
  if (ret != 0) {
    ads->state->enabled = false;
    return ret;
  }

  // A panel already touched gave its edge before
  (void)pbl_delayed_work_schedule(&pbl_sys_workq, &ads->state->work, PBL_NO_WAIT);

  return 0;
}

static int prv_disable(const struct pbl_touch *touch) {
  const struct pbl_touch_ads7846 *ads = prv_from_touch(touch);

  ads->state->enabled = false;
  ads->state->down = false;
  (void)pbl_delayed_work_cancel(&ads->state->work);

  return pbl_intc_disable(&ads->irq);
}

const struct pbl_touch_ops pbl_touch_ads7846_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
};

#include PBL_DT_INSTANCES(ads7846)
