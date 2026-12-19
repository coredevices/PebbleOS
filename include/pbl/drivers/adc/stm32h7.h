/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/adc/driver.h>
#include <pbl/drivers/clk.h>

/**
 * @defgroup drivers_adc_stm32h7 STM32H7 ADC
 * @ingroup drivers_adc
 * @brief @ref drivers_adc driver for the ADCs of the STM32H7.
 *
 * Channels are the inputs of the ADC, 0 to 19. ADC3 has the internal channels: the temperature
 * sensor on 18 and VREFINT on 19.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#define PBL_ADC_STM32H7__NUM_CHANNELS 20U

struct pbl_adc_stm32h7 {
  struct pbl_adc adc;
  // The ADC, and the block holding its common registers
  uintptr_t base;
  uintptr_t block;
  struct pbl_clk clk;
  // The voltage of VREF+, the full scale
  uint32_t vref_uv;
};

extern const struct pbl_adc_ops pbl_adc_stm32h7_ops;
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
    .base = (_block) + (_offset),                                                                  \
    .block = (_block),                                                                             \
    .clk = _clk,                                                                                   \
    .vref_uv = (_vref_uv),                                                                         \
  }

/** @} */
