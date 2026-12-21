/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/device.h>

/**
 * @defgroup drivers_led LED
 * @ingroup drivers
 * @brief LEDs, single color or multicolor, driven by an LED controller.
 *
 * A multicolor LED mixes its channels after a color; a single color LED ignores it. Consumers,
 * such as a backlight on an LED, keep the state and set it whole. Every call into the driver runs
 * with the device lock held, a recursive mutex.
 * @{
 */

/** Full brightness. */
#define PBL_LED_BRIGHTNESS_MAX 255U

struct pbl_led;

/** @brief The board's status LED. */
extern const struct pbl_led *const STATUS_LED;

/**
 * @brief Set an LED.
 *
 * @param led LED.
 * @param brightness Brightness, 0 (off) to @ref PBL_LED_BRIGHTNESS_MAX.
 * @param rgb_color Color as 0xRRGGBB, for multicolor LEDs.
 * @return 0, @c -ENODEV if the LED is not ready, or another negative errno.
 */
int pbl_led_set(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color);

/**
 * @brief Configure the controller of an LED again and set the LED, after the controller may have
 *        lost its configuration.
 *
 * @param led LED.
 * @param brightness Brightness, 0 (off) to @ref PBL_LED_BRIGHTNESS_MAX.
 * @param rgb_color Color as 0xRRGGBB, for multicolor LEDs.
 * @return 0, @c -ENODEV if the LED is not ready, or another negative errno.
 */
int pbl_led_refresh(const struct pbl_led *led, uint8_t brightness, uint32_t rgb_color);

/** @} */
