/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/adc/driver.h>
#include <pbl/drivers/clk.h>

/**
 * @defgroup drivers_adc_stm32h7 STM32H7 ADC
 * @ingroup drivers_adc
 * @brief @ref drivers_adc driver for the ADCs of the STM32H7 and of the STM32L5.
 *
 * Channels are the inputs of the ADC: 0 to 19 on the STM32H7, where ADC3 has the internal
 * channels, the temperature sensor on 18 and VREFINT on 19; 0 to 18 on the STM32L5, where ADC1
 * has them, VREFINT on 0, the temperature sensor on 17 and VBAT/3 on 18.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_ADC_STM32H7__NUM_CHANNELS 20U
#define PBL_ADC_STM32L5__NUM_CHANNELS 19U

// What sets the ADCs of a series apart
struct pbl_adc_stm32h7__info {
  // Highest kernel clock
  uint32_t max_hz;
  // Highest conversion result
  uint16_t full_scale;
  // Regulator start-up
  uint8_t regulator_us;
  // Start-up of the temperature sensor, the slowest internal channel
  uint8_t internal_us;
  // The internal channels of the ADC at offset 0, or 0xff
  uint8_t ch_vrefint;
  uint8_t ch_vsense;
  uint8_t ch_vbat;
  // Boost, channel preselection and linearity calibration
  bool h7;
};

struct pbl_adc_stm32h7 {
  struct pbl_adc adc;
  const struct pbl_adc_stm32h7__info *info;
  // The ADC, and the block holding its common registers
  uintptr_t base;
  uintptr_t block;
  struct pbl_clk clk;
  // The voltage of VREF+, the full scale
  uint32_t vref_uv;
};

extern const struct pbl_adc_ops pbl_adc_stm32h7_ops;
extern const struct pbl_adc_stm32h7__info pbl_adc_stm32h7__h7;
extern const struct pbl_adc_stm32h7__info pbl_adc_stm32h7__l5;
/** @endcond */

/**
 * @brief Define an ADC.
 *
 * @param sym Symbol of the ADC.
 * @param _name Name.
 * @param _block Registers of the ADC block.
 * @param _offset Offset of the ADC in the block.
 * @param _clk Bus clock of the block, a struct pbl_clk.
 * @param _vref_uv Voltage of VREF+, in microvolts.
 */
#define PBL_ADC_STM32H7_DEFINE(sym, _name, _block, _offset, _clk, _vref_uv)                        \
  PBL_ADC_STATE_DEFINE(sym);                                                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_adc_stm32h7, struct pbl_adc, adc) = {                        \
    .adc = PBL_ADC_INIT(sym, _name, nullptr, &pbl_adc_stm32h7_ops, PBL_ADC_STM32H7__NUM_CHANNELS), \
    .info = &pbl_adc_stm32h7__h7,                                                                  \
    .base = (_block) + (_offset),                                                                  \
    .block = (_block),                                                                             \
    .clk = _clk,                                                                                   \
    .vref_uv = (_vref_uv),                                                                         \
  }

/**
 * @brief Define an ADC of the STM32L5.
 *
 * @param sym Symbol of the ADC.
 * @param _name Name.
 * @param _block Registers of the ADC block.
 * @param _offset Offset of the ADC in the block: 0 for ADC1, which has the internal channels.
 * @param _clk Bus clock of the block, a struct pbl_clk.
 * @param _vref_uv Voltage of VREF+, in microvolts.
 */
#define PBL_ADC_STM32L5_DEFINE(sym, _name, _block, _offset, _clk, _vref_uv)                        \
  PBL_ADC_STATE_DEFINE(sym);                                                                       \
  PBL_DEVICE_INSTANCE(sym, struct pbl_adc_stm32h7, struct pbl_adc, adc) = {                        \
    .adc = PBL_ADC_INIT(sym, _name, nullptr, &pbl_adc_stm32h7_ops, PBL_ADC_STM32L5__NUM_CHANNELS), \
    .info = &pbl_adc_stm32h7__l5,                                                                  \
    .base = (_block) + (_offset),                                                                  \
    .block = (_block),                                                                             \
    .clk = _clk,                                                                                   \
    .vref_uv = (_vref_uv),                                                                         \
  }

/** @} */
