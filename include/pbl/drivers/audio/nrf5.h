/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/audio/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/gpio.h>
#include <pbl/kernel/irq.h>
#include <pbl/soc/nordic/psel.h>

/**
 * @defgroup drivers_audio_nrf5 nRF5 audio
 * @ingroup drivers_audio
 * @brief @ref drivers_audio devices of the nRF52: the PDM and I2S interfaces.
 *
 * The PDM interface records one or two digital microphones at 16 kHz from a 1.28 MHz clock;
 * its gain runs from -20 to +20 dB. The I2S interface plays mono at 16 kHz, sent as stereo with
 * both channels equal, and records one or two channels at 16 kHz, mono taking the left channel.
 * It runs as a slave when the link has @ref PBL_AUDIO_FMT_CODEC_MASTER, still providing a 4 MHz
 * master clock. Both run HFCLK from the crystal while streaming.
 *
 * The I2S interface is one DAI streaming both directions of its link, each needing its data pin.
 * Its configuration cannot change while it runs, so a direction joining or leaving the other
 * restarts it: the capture path runs only while something records, and the direction that goes
 * on loses the rest of the block in flight, flagged as an xrun.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_audio_nrf5_pdm_state {
  uint8_t next;
  bool started;
};
/** @endcond */

/** @brief PDM interface. */
struct pbl_audio_nrf5_pdm {
  /** DAI. */
  struct pbl_audio_dai dai;
  /** Register base address. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** HFCLK, run from the crystal while streaming. */
  struct pbl_clk hfclk;
  /** Clock pin. */
  struct pbl_gpio clk;
  /** CLK pin select value. */
  uint32_t clk_psel;
  /** Data pin. */
  struct pbl_gpio din;
  /** DIN pin select value. */
  uint32_t din_psel;
  /** Driver runtime state. */
  struct pbl_audio_nrf5_pdm_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_audio_dai_ops pbl_audio_nrf5_pdm_ops;
/** @endcond */

/**
 * @brief PDM interrupt handler, connected by the instance.
 *
 * @param pdm PDM interface.
 */
void pbl_audio_nrf5_pdm_irq_handler(const struct pbl_audio_nrf5_pdm *pdm);

/**
 * @brief Define the PDM interface, a capture DAI.
 *
 * @param sym Symbol of the DAI.
 * @param _name Device name.
 * @param _base Register base address.
 * @param _irq Interrupt line.
 * @param _hfclk HFCLK, from PBL_CLK().
 * @param _clk Clock pin, from PBL_GPIO().
 * @param _clk_psel CLK pin select value, from PBL_SOC_NRF_PSEL().
 * @param _din Data pin, from PBL_GPIO().
 * @param _din_psel DIN pin select value, from PBL_SOC_NRF_PSEL().
 */
#define PBL_AUDIO_NRF5_PDM_DEFINE(sym, _name, _base, _irq, _hfclk, _clk, _clk_psel, _din,   \
                                  _din_psel)                                                \
  PBL_AUDIO_DAI_STATE_DEFINE(sym);                                                          \
  static struct pbl_audio_nrf5_pdm_state sym##_pdm_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_nrf5_pdm, struct pbl_audio_dai, dai){           \
    .dai = PBL_AUDIO_DAI_INIT(sym, _name, nullptr, &pbl_audio_nrf5_pdm_ops),                \
    .base = (_base),                                                                        \
    .irq = (_irq),                                                                          \
    .hfclk = _hfclk,                                                                        \
    .clk = _clk,                                                                            \
    .clk_psel = (_clk_psel),                                                                \
    .din = _din,                                                                            \
    .din_psel = (_din_psel),                                                                \
    .state = &sym##_pdm_state,                                                              \
  };                                                                                        \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_AUDIO_NRF5_PDM_IRQ_PRIO, pbl_audio_nrf5_pdm_irq_handler, \
                      &sym##_inst, 0)

/** @brief Most frames in a period of the first I2S stream, the size of its DMA blocks. */
#define PBL_AUDIO_NRF5_I2S_BOUNCE_FRAMES 512U

/** @cond INTERNAL_HIDDEN */
struct pbl_audio_nrf5_i2s_dir {
  int16_t *bounce[2];
  uint8_t bounce_idx;
  uint8_t ring_idx;
  size_t offset;
  bool started;
};

struct pbl_audio_nrf5_i2s_state {
  struct pbl_audio_nrf5_i2s_dir dirs[PBL_AUDIO_DIRS];
  size_t block_frames;
  uint8_t running;
};
/** @endcond */

/** @brief I2S interface. */
struct pbl_audio_nrf5_i2s {
  /** DAI. */
  struct pbl_audio_dai dai;
  /** Register base address. */
  uintptr_t base;
  /** Interrupt line. */
  pbl_irq_t irq;
  /** HFCLK, run from the crystal while streaming. */
  struct pbl_clk hfclk;
  /** Bit clock pin. */
  struct pbl_gpio sck;
  /** SCK pin select value. */
  uint32_t sck_psel;
  /** Frame clock pin. */
  struct pbl_gpio lrck;
  /** LRCK pin select value. */
  uint32_t lrck_psel;
  /** Master clock pin. */
  struct pbl_gpio mck;
  /** MCK pin select value. */
  uint32_t mck_psel;
  /** Data out pin, or none without playback. */
  struct pbl_gpio sdout;
  /** SDOUT pin select value. */
  uint32_t sdout_psel;
  /** Data in pin, or none without capture. */
  struct pbl_gpio sdin;
  /** SDIN pin select value. */
  uint32_t sdin_psel;
  /** Driver runtime state. */
  struct pbl_audio_nrf5_i2s_state *state;
};

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_audio_dai_ops pbl_audio_nrf5_i2s_ops;
/** @endcond */

/**
 * @brief I2S interrupt handler, connected by the instance.
 *
 * @param i2s I2S interface.
 */
void pbl_audio_nrf5_i2s_irq_handler(const struct pbl_audio_nrf5_i2s *i2s);

/**
 * @brief Define the I2S interface, a DAI playing, recording or both.
 *
 * The first stream sets the size of the DMA blocks both directions move, so its periods must fit
 * @ref PBL_AUDIO_NRF5_I2S_BOUNCE_FRAMES; a block is at most CONFIG_AUDIO_NRF5_I2S_BLOCK_FRAMES.
 *
 * @param sym Symbol of the DAI.
 * @param _name Device name.
 * @param _base Register base address.
 * @param _irq Interrupt line.
 * @param _hfclk HFCLK, from PBL_CLK().
 * @param _sck Bit clock pin, from PBL_GPIO().
 * @param _sck_psel SCK pin select value, from PBL_SOC_NRF_PSEL().
 * @param _lrck Frame clock pin, from PBL_GPIO().
 * @param _lrck_psel LRCK pin select value, from PBL_SOC_NRF_PSEL().
 * @param _mck Master clock pin, from PBL_GPIO().
 * @param _mck_psel MCK pin select value, from PBL_SOC_NRF_PSEL().
 * @param _sdout Data out pin, from PBL_GPIO(), with a null port without playback.
 * @param _sdout_psel SDOUT pin select value, from PBL_SOC_NRF_PSEL(), or
 *        PBL_SOC_NRF_PSEL_DISCONNECTED without playback.
 * @param _sdin Data in pin, from PBL_GPIO(), with a null port without capture.
 * @param _sdin_psel SDIN pin select value, from PBL_SOC_NRF_PSEL(), or
 *        PBL_SOC_NRF_PSEL_DISCONNECTED without capture.
 */
#define PBL_AUDIO_NRF5_I2S_DEFINE(sym, _name, _base, _irq, _hfclk, _sck, _sck_psel, _lrck,  \
                                  _lrck_psel, _mck, _mck_psel, _sdout, _sdout_psel, _sdin,  \
                                  _sdin_psel)                                               \
  PBL_AUDIO_DAI_STATE_DEFINE(sym);                                                          \
  static struct pbl_audio_nrf5_i2s_state sym##_i2s_state;                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_audio_nrf5_i2s, struct pbl_audio_dai, dai){           \
    .dai = PBL_AUDIO_DAI_INIT(sym, _name, nullptr, &pbl_audio_nrf5_i2s_ops),                \
    .base = (_base),                                                                        \
    .irq = (_irq),                                                                          \
    .hfclk = _hfclk,                                                                        \
    .sck = _sck,                                                                            \
    .sck_psel = (_sck_psel),                                                                \
    .lrck = _lrck,                                                                          \
    .lrck_psel = (_lrck_psel),                                                              \
    .mck = _mck,                                                                            \
    .mck_psel = (_mck_psel),                                                                \
    .sdout = _sdout,                                                                        \
    .sdout_psel = (_sdout_psel),                                                            \
    .sdin = _sdin,                                                                          \
    .sdin_psel = (_sdin_psel),                                                              \
    .state = &sym##_i2s_state,                                                              \
  };                                                                                        \
  PBL_IRQ_CONNECT_NUM(_irq, CONFIG_AUDIO_NRF5_I2S_IRQ_PRIO, pbl_audio_nrf5_i2s_irq_handler, \
                      &sym##_inst, 0)

/** @} */
