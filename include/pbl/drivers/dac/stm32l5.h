/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/clk.h>
#include <pbl/drivers/dac/driver.h>

/**
 * @defgroup drivers_dac_stm32l5 STM32L5 DAC
 * @ingroup drivers_dac
 * @brief @ref drivers_dac driver for the channels of the DAC of the STM32L5.
 *
 * Each channel of the DAC is a device with a single channel, 0, which drives the pin of the
 * channel through its buffer and the peripherals on the chip, ADC2 among them.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_dac_stm32l5 {
  struct pbl_dac dac;
  // The registers of the DAC, which its channels share
  uintptr_t base;
  struct pbl_clk clk;
  // The channel of the DAC, 1 or 2
  uint8_t channel;
  // The voltage of VREF+, the full scale
  uint32_t vref_uv;
};

extern const struct pbl_dac_ops pbl_dac_stm32l5_ops;
/** @endcond */

/**
 * @brief Define a channel of the DAC.
 *
 * @param sym Symbol of the channel.
 * @param _name Name.
 * @param _base Registers of the DAC.
 * @param _channel Channel of the DAC, 1 or 2.
 * @param _clk Clock of the DAC, a struct pbl_clk.
 * @param _vref_uv Voltage of VREF+, in microvolts.
 */
#define PBL_DAC_STM32L5_DEFINE(sym, _name, _base, _channel, _clk, _vref_uv) \
  PBL_DAC_STATE_DEFINE(sym);                                                \
  PBL_DEVICE_INSTANCE(sym, struct pbl_dac_stm32l5, struct pbl_dac, dac) = { \
    .dac = PBL_DAC_INIT(sym, _name, nullptr, &pbl_dac_stm32l5_ops, 1U),     \
    .base = (_base),                                                        \
    .clk = _clk,                                                            \
    .channel = (_channel),                                                  \
    .vref_uv = (_vref_uv),                                                  \
  }

/** @} */
