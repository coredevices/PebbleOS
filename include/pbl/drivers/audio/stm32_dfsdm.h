/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/drivers/audio/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/dma.h>
#include <pbl/drivers/pinctrl.h>

/**
 * @defgroup drivers_audio_stm32_dfsdm STM32 DFSDM
 * @ingroup drivers_audio
 * @brief @ref drivers_audio DAI driver for a filter of the STM32 DFSDM, capturing a PDM
 * microphone.
 *
 * The block clocks the microphone from its audio clock, divided to the nearest of the clock the
 * microphones take; the sinc filter decimates by as much as gives the rate. The DMA controller
 * moves the conversions to a ring, from which the driver removes the offset of the microphone and
 * applies the gain into the periods of the stream.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_audio_stm32_dfsdm_state {
  struct pbl_audio_stream stream;
  uint32_t *ring;
  size_t half_words;
  size_t frame;
  int64_t dc;
  int32_t gain;
  uint32_t settle;
  uint8_t shift;
  uint8_t half;
  uint8_t period;
  bool mute;
};
/** @endcond */

/** @brief A filter of the STM32 DFSDM, with the channel of its microphone. */
struct pbl_audio_stm32_dfsdm {
  /** DAI. */
  struct pbl_audio_dai dai;
  /** Registers of the block. */
  uintptr_t base;
  /** Filter. */
  uint8_t filter;
  /** Channel of the microphone. */
  uint8_t channel;
  /** Serial interface type, as the SITP field takes it. */
  uint8_t type;
  /** Serial clock, as the SPICKSEL field takes it. */
  uint8_t clk_src;
  /** Order of the sinc filter, 1 to 5. */
  uint8_t order;
  /** Clock the microphones take, in Hz. */
  uint32_t ckout_hz;
  /** Clock of the block. */
  struct pbl_clk clk;
  /** Audio clock, the serial clock is divided from. */
  struct pbl_clk audio_clk;
  /** DMA channel. */
  const struct pbl_dma_chan *dma;
  /** Pins. */
  const struct pbl_pinctrl *pinctrl;
  /** Runtime state. */
  struct pbl_audio_stm32_dfsdm_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_audio_dai_ops pbl_audio_stm32_dfsdm_ops;
/** @endcond */

/**
 * @brief Define a filter of the STM32 DFSDM.
 *
 * @param sym Symbol of the DAI.
 * @param _name Name.
 * @param _base Registers of the block.
 * @param _filter Filter.
 * @param _channel Channel of the microphone.
 * @param _type Serial interface type, as the SITP field takes it.
 * @param _clk_src Serial clock, as the SPICKSEL field takes it.
 * @param _order Order of the sinc filter, 1 to 5.
 * @param _ckout_hz Clock the microphones take, in Hz.
 * @param _clk Clock of the block, from PBL_CLK().
 * @param _audio_clk Audio clock, from PBL_CLK().
 * @param _dma DMA channel.
 * @param _pinctrl Pin control state.
 */
#define PBL_AUDIO_STM32_DFSDM_DEFINE(sym, _name, _base, _filter, _channel, _type, _clk_src, \
                                     _order, _ckout_hz, _clk, _audio_clk, _dma, _pinctrl)   \
  PBL_AUDIO_DAI_STATE_DEFINE(sym);                                                          \
  static struct pbl_audio_stm32_dfsdm_state sym##_dfsdm_state;                              \
  static const struct pbl_pinctrl sym##_dfsdm_pins = PBL_PINCTRL(_pinctrl, nullptr, 0);     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_stm32_dfsdm, struct pbl_audio_dai, dai) = {     \
    .dai = PBL_AUDIO_DAI_INIT(sym, _name, nullptr, &pbl_audio_stm32_dfsdm_ops),             \
    .base = (_base),                                                                        \
    .filter = (_filter),                                                                    \
    .channel = (_channel),                                                                  \
    .type = (_type),                                                                        \
    .clk_src = (_clk_src),                                                                  \
    .order = (_order),                                                                      \
    .ckout_hz = (_ckout_hz),                                                                \
    .clk = _clk,                                                                            \
    .audio_clk = _audio_clk,                                                                \
    .dma = (_dma),                                                                          \
    .pinctrl = &sym##_dfsdm_pins,                                                           \
    .state = &sym##_dfsdm_state,                                                            \
  }

/** @} */
