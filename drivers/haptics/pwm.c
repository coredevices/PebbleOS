/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/haptics/pwm.h>
#include <pbl/drivers/pwm.h>
#include <pbl/drivers/regulator.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_haptics_pwm, CONFIG_DRIVER_HAPTICS_LOG_LEVEL);

static const struct pbl_haptics_pwm *prv_get(const struct pbl_haptics *haptics) {
  return PBL_CONTAINER_OF(haptics, const struct pbl_haptics_pwm, haptics);
}

static int prv_power(const struct pbl_haptics_pwm *dev, bool on) {
  int ret;

  if (on == dev->state->powered) {
    return 0;
  }

  ret = on ? pbl_regulator_enable(dev->supply) : pbl_regulator_disable(dev->supply);
  if (ret != 0) {
    return ret;
  }

  dev->state->powered = on;

  return 0;
}

//! Drives the motor forward at @p amplitude, or backward when @p reverse.
static int prv_drive(const struct pbl_haptics_pwm *dev, uint8_t amplitude, bool reverse) {
  struct pbl_pwm_state state;
  uint32_t duty = amplitude;
  uint32_t scale = PBL_HAPTICS_AMPLITUDE_MAX;
  int ret;

  if (dev->bidirectional) {
    duty =
        reverse ? (PBL_HAPTICS_AMPLITUDE_MAX - amplitude) : (PBL_HAPTICS_AMPLITUDE_MAX + amplitude);
    scale = 2U * PBL_HAPTICS_AMPLITUDE_MAX;
  }

  pbl_pwm_init_state(&dev->pwm, &state);
  ret = pbl_pwm_set_relative_duty_cycle(&state, duty, scale);
  if (ret != 0) {
    return ret;
  }

  state.enabled = true;

  return pbl_pwm_apply(&dev->pwm, &state);
}

//! Stops driving the motor. A disabled output is low, which drives a bidirectional motor
//! backward: without an H-bridge enable to disable, it is held at 50% instead.
static int prv_stop(const struct pbl_haptics_pwm *dev) {
  int ret;

  if (dev->bidirectional && !pbl_gpio_is_connected(&dev->enable)) {
    return prv_drive(dev, 0U, false);
  }

  ret = pbl_gpio_set(&dev->enable, false);
  if (ret != 0) {
    return ret;
  }

  return pbl_pwm_disable(&dev->pwm);
}

static int prv_init(const struct pbl_haptics *haptics) {
  const struct pbl_haptics_pwm *dev = prv_get(haptics);
  int ret;

  ret = pbl_gpio_configure(&dev->enable, PBL_GPIO_OUTPUT_INACTIVE);
  if (ret != 0) {
    return ret;
  }

  return prv_stop(dev);
}

static int prv_on(const struct pbl_haptics *haptics, uint8_t amplitude) {
  const struct pbl_haptics_pwm *dev = prv_get(haptics);
  int ret;

  ret = prv_power(dev, true);
  if (ret != 0) {
    return ret;
  }

  // The output is at the new duty cycle before the H-bridge is enabled
  ret = prv_drive(dev, amplitude, false);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_set(&dev->enable, true);
  if (ret != 0) {
    return ret;
  }

  dev->state->amplitude = amplitude;

  return 0;
}

static int prv_off(const struct pbl_haptics *haptics) {
  const struct pbl_haptics_pwm *dev = prv_get(haptics);
  int ret;

  if (dev->bidirectional && dev->state->amplitude != 0U) {
    ret = prv_drive(dev, dev->state->amplitude, true);
    if (ret == 0) {
      pbl_sleep_ms(CONFIG_HAPTICS_PWM_BRAKE_MS);
    } else {
      PBL_LOG_WRN("Could not brake (%d)", ret);
    }
  }

  dev->state->amplitude = 0U;

  ret = prv_stop(dev);
  if (ret != 0) {
    return ret;
  }

  return prv_power(dev, false);
}

const struct pbl_haptics_ops pbl_haptics_pwm_ops = {
  .init = prv_init,
  .on = prv_on,
  .off = prv_off,
};

#include PBL_DT_INSTANCES(pwm_vibrator)
