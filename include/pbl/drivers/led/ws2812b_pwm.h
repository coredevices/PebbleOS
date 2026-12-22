/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/led/driver.h>
#include <pbl/drivers/pwm.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_led_ws2812b_pwm WS2812B on PWM
 * @ingroup drivers_led
 * @brief Worldsemi WS2812B RGB LED on a PWM output.
 *
 * Each LED bit is a period of the output, with a short pulse for a 0 and a long one for a 1. The
 * controller has to output sequences, pbl_pwm_play_sequence(). The LED is the first of its chain
 * and keeps its supply on only while it is lit.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
// Green, red and blue bits, then the line low
#define WS2812B_PWM_SEQ_LEN 25U

struct pbl_led_ws2812b_pwm_state {
  uint32_t seq[WS2812B_PWM_SEQ_LEN];
  bool on;
};
/** @endcond */

/** @brief WS2812B on a PWM output. */
struct pbl_led_ws2812b_pwm {
  /** LED. */
  struct pbl_led led;
  /** PWM output. */
  struct pbl_pwm pwm;
  /** Supply, or NULL. */
  const struct pbl_regulator *supply;
  /** Runtime state. */
  struct pbl_led_ws2812b_pwm_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_led_ops pbl_led_ws2812b_pwm_ops;
int pbl_led_ws2812b_pwm_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define a WS2812B on a PWM output.
 *
 * @param sym Symbol of the instance.
 * @param _pwm PWM output, from PBL_PWM(), with a period of 1.25 to 1.9 us.
 * @param _supply Supply, or NULL.
 */
#define PBL_LED_WS2812B_PWM_DEFINE(sym, _pwm, _supply)                                             \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  static struct pbl_led_ws2812b_pwm_state sym##_ws2812b_state;                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_led_ws2812b_pwm, struct pbl_led, led) = {                    \
    .led =                                                                                         \
        PBL_LED_INIT(sym, "ws2812b", pbl_led_ws2812b_pwm_init, nullptr, &pbl_led_ws2812b_pwm_ops), \
    .pwm = _pwm,                                                                                   \
    .supply = (_supply),                                                                           \
    .state = &sym##_ws2812b_state,                                                                 \
  }

/** @} */
