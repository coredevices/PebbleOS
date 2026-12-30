/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/audio/driver.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/regulator.h>

/**
 * @defgroup drivers_audio_amp_gpio GPIO amplifier
 * @ingroup drivers_audio
 * @brief Amplifier switched by an enable GPIO, with an optional supply.
 *
 * Some class-D amplifiers select their mode from the number of pulses on the enable line before
 * it stays active: the driver sends @c mode_pulses pulses of @c pulse_us high and low first, with
 * interrupts locked, so the line has to be a GPIO of the SoC, not one behind a bus, unless there
 * are no mode pulses.
 *
 * @code{.c}
 * PBL_AUDIO_AMP_GPIO_DEFINE(s_amp, "amp", PBL_GPIO(&dt_gpio1, 0, 0), nullptr,
 *                           .mode_pulses = 1, .pulse_us = 2, .settle_us = 2000);
 * @endcode
 * @{
 */

/** @brief GPIO amplifier. */
struct pbl_audio_amp_gpio {
  /** Amplifier. */
  struct pbl_audio_amp amp;
  /** Enable line. */
  struct pbl_gpio enable;
  /** Supply, or NULL. */
  const struct pbl_regulator *supply;
  /** Mode pulses sent before enabling. */
  uint8_t mode_pulses;
  /** Length of each half of a mode pulse, in microseconds. */
  uint16_t pulse_us;
  /** Time to settle once the line is driven inactive, in microseconds. */
  uint16_t settle_us;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_audio_amp_ops pbl_audio_amp_gpio_ops;
int pbl_audio_amp_gpio_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define a GPIO amplifier.
 *
 * @param sym Symbol of the amplifier.
 * @param _name Device name.
 * @param _enable Enable line, from PBL_GPIO().
 * @param _supply Supply, or NULL.
 * @param ... Further fields: @c mode_pulses, @c pulse_us, @c settle_us.
 */
#define PBL_AUDIO_AMP_GPIO_DEFINE(sym, _name, _enable, _supply, ...)                               \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_amp_gpio, struct pbl_audio_amp, amp) = {               \
    .amp =                                                                                         \
        PBL_AUDIO_AMP_INIT(sym, _name, pbl_audio_amp_gpio_init, nullptr, &pbl_audio_amp_gpio_ops), \
    .enable = _enable,                                                                             \
    .supply = (_supply),                                                                           \
    __VA_ARGS__                                                                                    \
  }

/**
 * @brief Define an amplifier switched by its enable line alone.
 *
 * @param sym Symbol of the amplifier.
 * @param _name Device name.
 * @param _enable Enable line, from PBL_GPIO().
 * @param _supply Supply, or NULL.
 */
#define PBL_AUDIO_SIMPLE_AMP_DEFINE(sym, _name, _enable, _supply)                                  \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_amp_gpio, struct pbl_audio_amp, amp) = {               \
    .amp =                                                                                         \
        PBL_AUDIO_AMP_INIT(sym, _name, pbl_audio_amp_gpio_init, nullptr, &pbl_audio_amp_gpio_ops), \
    .enable = _enable,                                                                             \
    .supply = (_supply),                                                                           \
  }

/**
 * @brief Define an Awinic AW8155 amplifier, its mode selected by pulses on its control line.
 *
 * @param sym Symbol of the amplifier.
 * @param _name Device name.
 * @param _mode_gpio Control line, from PBL_GPIO().
 * @param _mode Mode, as the number of rising edges: 1, 2 or 4.
 * @param _supply Supply, or NULL.
 */
#define PBL_AUDIO_AW8155_DEFINE(sym, _name, _mode_gpio, _mode, _supply)                            \
  static_assert((_mode) == 1 || (_mode) == 2 || (_mode) == 4, "mode 1, 2 or 4");                   \
  PBL_DEVICE_STATE_DEFINE(sym);                                                                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_amp_gpio, struct pbl_audio_amp, amp) = {               \
    .amp =                                                                                         \
        PBL_AUDIO_AMP_INIT(sym, _name, pbl_audio_amp_gpio_init, nullptr, &pbl_audio_amp_gpio_ops), \
    .enable = _mode_gpio,                                                                          \
    .supply = (_supply),                                                                           \
    .mode_pulses = (_mode) - 1,                                                                    \
    .pulse_us = 2U,                                                                                \
    .settle_us = 2000U,                                                                            \
  }

/** @} */
