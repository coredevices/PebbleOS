/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pbl/drivers/adc/driver.h>
#include <pbl/drivers/nvmem.h>
#include <pbl/drivers/sensor/driver.h>

/**
 * @defgroup drivers_sensor_temp_stm32f4_adc STM32F4 temperature sensor
 * @ingroup drivers_sensor
 * @brief Temperature sensor on ADC1 of the STM32F42x and STM32F43x, read against VREFINT with
 * its factory calibration.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_temp_stm32f4_adc_state {
  // The sensor at the two temperatures and VREFINT, as read at 3.3 V
  uint16_t ts_cal1;
  uint16_t ts_cal2;
  uint16_t vrefint_cal;
};

struct pbl_temp_stm32f4_adc {
  struct pbl_sensor sensor;
  const struct pbl_adc *adc;
  struct pbl_nvmem_cell vrefint;
  struct pbl_nvmem_cell ts_cal1;
  struct pbl_nvmem_cell ts_cal2;
  struct pbl_temp_stm32f4_adc_state *state;
};

extern const struct pbl_sensor_ops pbl_temp_stm32f4_adc_ops;
extern const struct pbl_sensor_chan pbl_temp_stm32f4_adc_chans[1];
/** @endcond */

/**
 * @brief Define the temperature sensor.
 *
 * @param sym Symbol.
 * @param _name Device name.
 * @param _adc ADC1, its parent.
 * @param _vrefint VREFINT read at 3.3 V, a struct pbl_nvmem_cell.
 * @param _ts_cal1 The sensor read at 3.3 V and 30 degrees, a struct pbl_nvmem_cell.
 * @param _ts_cal2 The sensor read at 3.3 V and 110 degrees, a struct pbl_nvmem_cell.
 */
#define PBL_TEMP_STM32F4_ADC_DEFINE(sym, _name, _adc, _vrefint, _ts_cal1, _ts_cal2)       \
  PBL_SENSOR_STATE_DEFINE(sym);                                                           \
  static struct pbl_temp_stm32f4_adc_state sym##_adc_state;                               \
  PBL_DEVICE_INSTANCE(sym, struct pbl_temp_stm32f4_adc, struct pbl_sensor, sensor) = {    \
    .sensor = PBL_SENSOR_INIT(sym, _name, &(_adc)->dev, &pbl_temp_stm32f4_adc_ops,        \
                              pbl_temp_stm32f4_adc_chans, 0U, PBL_SENSOR_MOUNT_IDENTITY), \
    .adc = (_adc),                                                                        \
    .vrefint = _vrefint,                                                                  \
    .ts_cal1 = _ts_cal1,                                                                  \
    .ts_cal2 = _ts_cal2,                                                                  \
    .state = &sym##_adc_state,                                                            \
  }

/** @} */
