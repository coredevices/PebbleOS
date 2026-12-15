/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/audio/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/pdm/pdm.h>

/**
 * @defgroup drivers_audio_stm32f4_i2s STM32F4 I2S
 * @ingroup drivers_audio
 * @brief DAI driver for the I2S mode of the STM32F4 SPI controllers, capturing a PDM microphone.
 *
 * The controller, master receiver, clocks the microphone with its bit clock and takes its PDM
 * bits as 16-bit words, which the DMA controller moves to a ring. The halves of the ring go
 * through a PDM filter into the periods of the stream, mono. The bit clock comes from the I2S
 * kernel clock, divided by 32 times an even or odd divider of at least 4.
 *
 * @code{.c}
 * PBL_AUDIO_STM32F4_I2S_DEFINE(s_i2s2, "i2s2", 0x40003800, PBL_CLK(&s_rcc.ctrl, 0x80 + 14),
 *                              PBL_CLK(&s_rcc.ctrl, STM32F4_CLK_ID(1, CLK_I2S)),
 *                              PBL_DMA_CHAN(&s_dma1, 3, 0, 0x400), s_i2s2_pins);
 * @endcode
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_audio_stm32f4_i2s_state {
  struct pbl_audio_stream stream;
  struct pbl_pdm_filter filter;
  uint8_t *ring;
  size_t half_bytes;
  uint32_t decimation;
  size_t frame;
  uint8_t half;
  uint8_t period;
  bool mute;
};
/** @endcond */

/** @brief STM32F4 I2S. */
struct pbl_audio_stm32f4_i2s {
  /** DAI. */
  struct pbl_audio_dai dai;
  /** Registers. */
  uintptr_t base;
  /** Bus clock. */
  struct pbl_clk pclk;
  /** Kernel clock of the bit clock generator. */
  struct pbl_clk i2sclk;
  /** Receive DMA channel. */
  const struct pbl_dma_chan *dma;
  /** Pins. */
  struct pbl_pinctrl pinctrl;
  /** Runtime state. */
  struct pbl_audio_stm32f4_i2s_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_audio_dai_ops pbl_audio_stm32f4_i2s_ops;
/** @endcond */

/**
 * @brief Define an STM32F4 I2S.
 *
 * @param sym Symbol of the DAI.
 * @param _name Name.
 * @param _base Register base address.
 * @param _pclk Bus clock, from PBL_CLK().
 * @param _i2sclk Kernel clock, from PBL_CLK().
 * @param _rx Receive DMA channel.
 * @param _pinctrl Default pin control state.
 */
#define PBL_AUDIO_STM32F4_I2S_DEFINE(sym, _name, _base, _pclk, _i2sclk, _rx, _pinctrl)  \
  PBL_AUDIO_DAI_STATE_DEFINE(sym);                                                      \
  static struct pbl_audio_stm32f4_i2s_state sym##_i2s_state;                            \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_stm32f4_i2s, struct pbl_audio_dai, dai) = { \
    .dai = PBL_AUDIO_DAI_INIT(sym, _name, nullptr, &pbl_audio_stm32f4_i2s_ops),         \
    .base = (_base),                                                                    \
    .pclk = _pclk,                                                                      \
    .i2sclk = _i2sclk,                                                                  \
    .dma = (_rx),                                                                       \
    .pinctrl = PBL_PINCTRL(_pinctrl, nullptr, 0),                                       \
    .state = &sym##_i2s_state,                                                          \
  }

/** @} */
