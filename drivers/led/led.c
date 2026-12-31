/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/led/driver.h>
#include <pbl/logging/logging.h>

PBL_LOG_MODULE_DEFINE(driver_led, CONFIG_DRIVER_LED_LOG_LEVEL);

PBL_DEVICE_CLASS_DEFINE(pbl_led_class, "led");

static void prv_lock(const struct pbl_led *led) {
  pbl_mutex_lock(&led->state->lock, PBL_FOREVER);
}

static void prv_unlock(const struct pbl_led *led) {
  pbl_mutex_unlock(&led->state->lock);
}

int pbl_led_set(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color) {
  int ret;

  if (!pbl_device_is_ready(&led->dev)) {
    return -ENODEV;
  }

  prv_lock(led);
  ret = led->ops->set(led, brightness, rgb_color);
  prv_unlock(led);

  return ret;
}

int pbl_led_refresh(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color) {
  int ret;

  if (!pbl_device_is_ready(&led->dev)) {
    return -ENODEV;
  }

  prv_lock(led);
  if (led->ops->refresh == nullptr) {
    ret = led->ops->set(led, brightness, rgb_color);
  } else {
    ret = led->ops->refresh(led, brightness, rgb_color);
  }
  prv_unlock(led);

  return ret;
}
