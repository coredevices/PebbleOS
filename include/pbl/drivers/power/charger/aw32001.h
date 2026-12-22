/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/adc.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/power/battery.h>
#include <pbl/drivers/power/charger/driver.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_charger_aw32001 AW32001 charger
 * @ingroup drivers_charger
 * @brief @ref drivers_charger driver for the Awinic AW32001.
 *
 * It measures the battery voltage alone, through an ADC input: the current and the temperature it
 * reports are 0. It reports external power changes if a GPIO detects VBUS.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_charger_aw32001_data {
  const struct pbl_charger_aw32001 *chg;
  struct pbl_delayed_work debounce;
};

struct pbl_charger_aw32001 {
  struct pbl_charger charger;
  struct pbl_i2c_dev i2c;
  // Charge voltage and current from its description
  const struct pbl_battery *battery;
  struct pbl_adc_channel vbat;
  struct pbl_gpio vbus;
  struct pbl_charger_aw32001_data *data;
};

extern const struct pbl_charger_ops pbl_charger_aw32001_ops;
/** @endcond */

/**
 * @brief Define an AW32001.
 *
 * @param sym Symbol of the charger.
 * @param _bus I2C bus.
 * @param _addr 7-bit I2C address.
 * @param _battery Battery, a struct pbl_battery.
 * @param _vbat ADC input of the battery voltage, a struct pbl_adc_channel.
 * @param ... GPIO that is active with VBUS present, from PBL_GPIO(), if any.
 */
#define PBL_CHARGER_AW32001_DEFINE(sym, _bus, _addr, _battery, _vbat, ...)               \
  PBL_CHARGER_STATE_DEFINE(sym);                                                         \
  static struct pbl_charger_aw32001_data sym##_data;                                     \
  PBL_DEVICE_INSTANCE(sym, struct pbl_charger_aw32001, struct pbl_charger, charger) = {  \
    .charger = PBL_CHARGER_INIT(sym, "aw32001", &(_bus)->dev, &pbl_charger_aw32001_ops), \
    .i2c = PBL_I2C_DEV(_bus, _addr),                                                     \
    .battery = (_battery),                                                               \
    .vbat = _vbat,                                                                       \
    __VA_OPT__(.vbus = __VA_ARGS__, ).data = &sym##_data,                                \
  }

/** @} */
