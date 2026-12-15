/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/adc/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/pinctrl.h>

/**
 * @defgroup drivers_adc_stm32f4 STM32F4 ADC
 * @ingroup drivers_adc
 * @brief @ref drivers_adc driver for the ADCs of the STM32F4 series.
 *
 * Channels are the inputs of the ADC, 0 to 15. ADC1 adds its internal channels: VREFINT on 17
 * and the temperature sensor on 18, 16 on the parts that do not share it with VBAT.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_ADC_STM32F4__NUM_CHANNELS          16U
#define PBL_ADC_STM32F4__NUM_CHANNELS_INTERNAL 19U

struct pbl_adc_stm32f4 {
  struct pbl_adc adc;
  // The ADC, and the block holding the common registers
  uintptr_t base;
  uintptr_t block;
  // The registers of the ADC, and the analog clock common to the block
  struct pbl_clk clk;
  struct pbl_clk common_clk;
  struct pbl_pinctrl pinctrl;
  uint32_t max_hz;
  // The voltage of VREF+, the full scale
  uint32_t vref_uv;
};

extern const struct pbl_adc_ops pbl_adc_stm32f4_ops;
/** @endcond */

/**
 * @brief Define an ADC.
 *
 * @param sym Symbol of the ADC.
 * @param _name Name.
 * @param _block Registers of the ADC block.
 * @param _offset Offset of the ADC in the block: 0 for ADC1, which has the internal channels.
 * @param _clk Clock of the ADC, a struct pbl_clk.
 * @param _common_clk Clock common to the block, a struct pbl_clk.
 * @param _pins Analog inputs, a pin state, or nullptr.
 * @param _max_hz Highest clock of the analog part, in Hz.
 * @param _vref_uv Voltage of VREF+, in microvolts.
 */
#define PBL_ADC_STM32F4_DEFINE(sym, _name, _block, _offset, _clk, _common_clk, _pins, _max_hz, \
                               _vref_uv)                                                       \
  PBL_ADC_STATE_DEFINE(sym);                                                                   \
  PBL_DEVICE_INSTANCE(sym, struct pbl_adc_stm32f4, struct pbl_adc, adc) = {                    \
    .adc = PBL_ADC_INIT(sym, _name, nullptr, &pbl_adc_stm32f4_ops,                             \
                        ((_offset) == 0U) ? PBL_ADC_STM32F4__NUM_CHANNELS_INTERNAL             \
                                          : PBL_ADC_STM32F4__NUM_CHANNELS),                    \
    .base = (_block) + (_offset),                                                              \
    .block = (_block),                                                                         \
    .clk = _clk,                                                                               \
    .common_clk = _common_clk,                                                                 \
    .pinctrl = PBL_PINCTRL(_pins, nullptr, 0U),                                                \
    .max_hz = (_max_hz),                                                                       \
    .vref_uv = (_vref_uv),                                                                     \
  }

/** @} */
