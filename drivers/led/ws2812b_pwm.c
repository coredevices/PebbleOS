/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/led/ws2812b_pwm.h>
#include <pbl/kernel/delay.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#define WS2812B_MIN_PERIOD_NS 1250U
#define WS2812B_MAX_PERIOD_NS 1900U
#define WS2812B_T0H_NS        300U
#define WS2812B_T1H_NS        750U

#define WS2812B_POWER_ON_MS 1U
// The LED latches after 280 us low
#define WS2812B_LATCH_MS 1U

static const struct pbl_led_ws2812b_pwm *prv_get(const struct pbl_led *led) {
  return PBL_CONTAINER_OF(led, const struct pbl_led_ws2812b_pwm, led);
}

static uint32_t prv_scale(uint32_t rgb_color, unsigned int shift, uint8_t brightness) {
  return (((rgb_color >> shift) & 0xFFU) * brightness) / PBL_LED_BRIGHTNESS_MAX;
}

static int prv_send(const struct pbl_led_ws2812b_pwm *ws, uint32_t grb) {
  uint32_t *seq = ws->state->seq;
  int ret;

  for (unsigned int i = 0U; i < WS2812B_PWM_SEQ_LEN - 1U; i++) {
    seq[i] = (grb & PBL_BIT(23U - i)) != 0U ? WS2812B_T1H_NS : WS2812B_T0H_NS;
  }
  seq[WS2812B_PWM_SEQ_LEN - 1U] = 0U;

  ret = pbl_pwm_play_sequence(&ws->pwm, seq, WS2812B_PWM_SEQ_LEN);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(WS2812B_LATCH_MS);

  return 0;
}

static int prv_set(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color) {
  const struct pbl_led_ws2812b_pwm *ws = prv_get(led);
  // The LED takes green, then red, then blue
  uint32_t grb = (prv_scale(rgb_color, 8U, brightness) << 16) |
                 (prv_scale(rgb_color, 16U, brightness) << 8) |
                 prv_scale(rgb_color, 0U, brightness);
  int ret;

  if (ws->supply != nullptr && !ws->state->on) {
    ret = pbl_regulator_enable(ws->supply);
    if (ret != 0) {
      return ret;
    }

    ws->state->on = true;
    pbl_sleep_ms(WS2812B_POWER_ON_MS);
  }

  ret = prv_send(ws, grb);

  // Turned off before too, as the supply may stay on for others
  if (ws->state->on && grb == 0U) {
    ws->state->on = false;
    (void)pbl_regulator_disable(ws->supply);
  }

  return ret;
}

int pbl_led_ws2812b_pwm_init(const struct pbl_device *dev) {
  const struct pbl_led_ws2812b_pwm *ws =
      PBL_CONTAINER_OF(dev, const struct pbl_led_ws2812b_pwm, led.dev);

  if (ws->pwm.period < WS2812B_MIN_PERIOD_NS || ws->pwm.period > WS2812B_MAX_PERIOD_NS) {
    return -EINVAL;
  }

  return prv_set(&ws->led, 0U, 0U);
}

const struct pbl_led_ops pbl_led_ws2812b_pwm_ops = {
  .set = prv_set,
};

#include PBL_DT_INSTANCES(worldsemi_ws2812b_pwm)
