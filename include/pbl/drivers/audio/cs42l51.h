/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/audio/driver.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>

/**
 * @defgroup drivers_audio_cs42l51 CS42L51
 * @ingroup drivers_audio
 * @brief @ref drivers_audio codec driver for the Cirrus Logic CS42L51.
 *
 * Plays I2S frames from its link, as a slave of the master clock, on the headphone output.
 * @{
 */

/** @brief A CS42L51. */
struct pbl_audio_cs42l51 {
  /** Codec. */
  struct pbl_audio_codec codec;
  /** Control port. */
  struct pbl_i2c_dev i2c;
  /** Reset line, active while the chip is held in reset, or not connected. */
  struct pbl_gpio reset;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_audio_codec_ops pbl_audio_cs42l51_ops;
int pbl_audio_cs42l51_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define a CS42L51.
 *
 * @param sym Symbol of the codec.
 * @param _name Name.
 * @param _bus I2C bus.
 * @param _addr I2C address.
 * @param _reset Reset line, from PBL_GPIO(), or PBL_GPIO_NONE without one.
 */
#define PBL_AUDIO_CS42L51_DEFINE(sym, _name, _bus, _addr, _reset)                       \
  PBL_DEVICE_STATE_DEFINE(sym);                                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_cs42l51, struct pbl_audio_codec, codec) = { \
    .codec = PBL_AUDIO_CODEC_INIT(sym, _name, pbl_audio_cs42l51_init, &(_bus)->dev,     \
                                  &pbl_audio_cs42l51_ops),                              \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                    \
    .reset = _reset,                                                                    \
  }

/** @} */
