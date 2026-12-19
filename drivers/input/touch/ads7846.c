/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/input/touch/ads7846.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DECLARE(driver_touch, CONFIG_DRIVER_TOUCH_LOG_LEVEL);

// Control byte: 12 bits, differential. With the converter kept on the drivers of the panel stay
// on until the next conversion; powered down, the pen interrupt is on
#define CTRL_START  PBL_BIT(7)
#define CTRL_ADC_ON PBL_BIT(0)
#define CTRL_Y      (CTRL_START | (0x1U << 4))
#define CTRL_X      (CTRL_START | (0x5U << 4))

// A conversion: the control byte, then the result a clock later, most significant bit first
#define CONV_BYTES   3U
#define RESULT_SHIFT 3U
#define RESULT_MAX   0xfffU

// The first conversion of an axis is taken while its drivers settle
#define SETTLE     1U
#define SAMPLES    4U
#define AXIS_CONVS (SETTLE + SAMPLES)

#define POLL_MS 10U

static inline const struct pbl_touch_ads7846 *prv_from_touch(const struct pbl_touch *touch) {
  return PBL_CONTAINER_OF(touch, const struct pbl_touch_ads7846, touch);
}

static uint16_t prv_average(const uint8_t *rx) {
  uint32_t sum = 0U;

  for (uint32_t i = SETTLE; i < AXIS_CONVS; i++) {
    sum += (pbl_get_be16(&rx[(i * CONV_BYTES) + 1U]) >> RESULT_SHIFT) & RESULT_MAX;
  }

  return (uint16_t)(sum / SAMPLES);
}

// Converts both axes in a transfer; only the last conversion powers the chip down
static int prv_read(const struct pbl_touch_ads7846 *ads, uint16_t *x, uint16_t *y) {
  uint8_t tx[2U * AXIS_CONVS * CONV_BYTES] = {};
  uint8_t rx[sizeof(tx)];
  struct pbl_spi_xfer xfer = {.tx_buf = tx, .rx_buf = rx, .len = sizeof(tx)};
  int ret;

  for (uint32_t i = 0U; i < AXIS_CONVS; i++) {
    tx[i * CONV_BYTES] = CTRL_X | CTRL_ADC_ON;
    tx[(AXIS_CONVS + i) * CONV_BYTES] = CTRL_Y | CTRL_ADC_ON;
  }
  tx[sizeof(tx) - CONV_BYTES] = CTRL_Y;

  ret = pbl_spi_transfer(&ads->spi, &xfer, 1U);
  if (ret != 0) {
    return ret;
  }

  *x = prv_average(rx);
  *y = prv_average(&rx[AXIS_CONVS * CONV_BYTES]);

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
  uint16_t report_x;
  uint16_t report_y;
  bool down;
  bool report;
  bool was_reported;
  int ret = 0;

  pbl_touch_lock(&ads->touch);

  if (!state->enabled) {
    pbl_touch_unlock(&ads->touch);
    return;
  }

  down = pbl_gpio_get(&ads->pendown) > 0;
  if (down) {
    ret = prv_read(ads, &x, &y);
    down = ret == 0 && pbl_gpio_get(&ads->pendown) > 0;
  }

  // A pen lifted while converting may still read as down: a position is reported once the pen
  // is found down at the next poll
  report = down && state->pending;
  report_x = state->x;
  report_y = state->y;
  was_reported = state->reported;

  state->pending = down;
  state->reported = report;
  state->x = x;
  state->y = y;
  if (down) {
    (void)pbl_delayed_work_reschedule(&pbl_sys_workq, &state->work, PBL_MSEC(POLL_MS));
  }

  pbl_touch_unlock(&ads->touch);

  if (ret != 0) {
    PBL_LOG_ERR("Read failed (%d)", ret);
  }

  if (report) {
    pbl_touch_report(&ads->touch, true,
                     prv_scale(report_x, ads->x_min, ads->x_max, ads->touch.props.size_x),
                     prv_scale(report_y, ads->y_min, ads->y_max, ads->touch.props.size_y));
  } else if (was_reported) {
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
  const uint8_t tx[CONV_BYTES] = {CTRL_Y};
  struct pbl_spi_xfer xfer = {.tx_buf = tx, .len = sizeof(tx)};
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
  ret = pbl_spi_transfer(&ads->spi, &xfer, 1U);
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
  ads->state->pending = false;
  ads->state->reported = false;
  (void)pbl_delayed_work_cancel(&ads->state->work);

  return pbl_intc_disable(&ads->irq);
}

const struct pbl_touch_ops pbl_touch_ads7846_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
};

#include PBL_DT_INSTANCES(ads7846)
