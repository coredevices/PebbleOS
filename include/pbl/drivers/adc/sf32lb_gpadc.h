/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/adc/driver.h>
#include <pbl/drivers/clk.h>
#include <pbl/drivers/nvmem.h>

/**
 * @defgroup drivers_adc_sf32lb_gpadc SF32LB GPADC
 * @ingroup drivers_adc
 * @brief @ref drivers_adc driver for the GPADC of the SF32LB52 and SF32LB57.
 *
 * Channel 7 of the SF32LB52 is the battery, divided inside: its reads give the battery voltage.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
#ifdef CONFIG_SOC_SF32LB57
#define PBL_ADC_SF32LB_GPADC__NUM_CHANNELS 12U
#else
#define PBL_ADC_SF32LB_GPADC__NUM_CHANNELS 8U
#endif

// The transfer, as two points: a raw value and its voltage
struct pbl_adc_sf32lb_gpadc_state {
  int32_t raw_lo;
  int32_t uv_lo;
  int32_t raw_hi;
  int32_t uv_hi;
  // Battery voltage, and the one its channel converts to
  int32_t vbat_uv;
  int32_t vbat_ch_uv;
};

struct pbl_adc_sf32lb_gpadc {
  struct pbl_adc adc;
  uintptr_t base;
  uintptr_t cfg;
  struct pbl_clk clk;
  struct pbl_nvmem_cell cal;
  struct pbl_nvmem_cell ldo_ref;
  struct pbl_adc_sf32lb_gpadc_state *state;
};

extern const struct pbl_adc_ops pbl_adc_sf32lb_gpadc_ops;
/** @endcond */

/**
 * @brief Define the GPADC of a SF32LB52 or SF32LB57.
 *
 * @param sym Symbol of the ADC.
 * @param _name Name.
 * @param _base Registers.
 * @param _cfg HPSYS_CFG registers.
 * @param _clk Clock, from PBL_CLK().
 * @param _cal Calibration cell, from PBL_NVMEM_CELL(), or {} without one.
 * @param ... Optional cell with the trim of the reference LDO.
 */
#define PBL_ADC_SF32LB_GPADC_DEFINE(sym, _name, _base, _cfg, _clk, _cal, ...)    \
  PBL_ADC_STATE_DEFINE(sym);                                                     \
  static struct pbl_adc_sf32lb_gpadc_state sym##_gpadc_state;                    \
  PBL_DEVICE_INSTANCE(sym, struct pbl_adc_sf32lb_gpadc, struct pbl_adc, adc) = { \
    .adc = PBL_ADC_INIT(sym, _name, nullptr, &pbl_adc_sf32lb_gpadc_ops,          \
                        PBL_ADC_SF32LB_GPADC__NUM_CHANNELS),                     \
    .base = (_base),                                                             \
    .cfg = (_cfg),                                                               \
    .clk = _clk,                                                                 \
    .cal = _cal,                                                                 \
    .state = &sym##_gpadc_state,                                                 \
    __VA_OPT__(.ldo_ref = __VA_ARGS__)                                           \
  }

/** @} */
