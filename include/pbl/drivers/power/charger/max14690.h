/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/drivers/adc.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/mfd/max14690.h>
#include <pbl/drivers/pinctrl.h>
#include <pbl/drivers/power/battery.h>
#include <pbl/drivers/power/charger/driver.h>
#include <pbl/kernel/work.h>

/**
 * @defgroup drivers_charger_max14690 MAX14690 charger
 * @ingroup drivers_charger
 * @brief @ref drivers_charger driver for the charger of the Maxim MAX14690 PMIC.
 *
 * It measures the battery voltage alone, through the monitor multiplexer of the PMIC and the ADC
 * input its MON pin is wired to: the current and the temperature it reports are 0.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
struct pbl_charger_max14690_data {
  const struct pbl_charger_max14690 *chg;
  struct pbl_delayed_work debounce;
  bool enabled;
  uint8_t chg_cntl_b;
};

struct pbl_charger_max14690 {
  struct pbl_charger charger;
  // Charge voltage, termination and pre-charge from its description
  const struct pbl_battery *battery;
  uint32_t fast_charge_ua;
  struct pbl_adc_channel mon;
  struct pbl_irq_spec irq;
  struct pbl_pinctrl pinctrl;
  struct pbl_charger_max14690_data *data;
};

extern const struct pbl_charger_ops pbl_charger_max14690_ops;
/** @endcond */

/**
 * @brief Define the charger of a MAX14690.
 *
 * @param sym Symbol of the charger.
 * @param _pmic PMIC, a struct pbl_mfd_max14690.
 * @param _irq Interrupt of the PMIC, a struct pbl_irq_spec.
 * @param _fast_charge_ua Fast-charge current the board sets with RSET, in uA.
 * @param _battery Battery, a struct pbl_battery.
 * @param _mon ADC input the MON pin is wired to, a struct pbl_adc_channel.
 * @param _pins Pad of the interrupt line, a pin state, or nullptr.
 */
#define PBL_CHARGER_MAX14690_DEFINE(sym, _pmic, _irq, _fast_charge_ua, _battery, _mon, _pins) \
  PBL_CHARGER_STATE_DEFINE(sym);                                                              \
  static struct pbl_charger_max14690_data sym##_data;                                         \
  PBL_DEVICE_INSTANCE(sym, struct pbl_charger_max14690, struct pbl_charger, charger) = {      \
    .charger =                                                                                \
        PBL_CHARGER_INIT(sym, "max14690_charger", &(_pmic)->dev, &pbl_charger_max14690_ops),  \
    .battery = (_battery),                                                                    \
    .fast_charge_ua = (_fast_charge_ua),                                                      \
    .mon = _mon,                                                                              \
    .irq = _irq,                                                                              \
    .pinctrl = PBL_PINCTRL(_pins, nullptr, 0U),                                               \
    .data = &sym##_data,                                                                      \
  }

/** @} */
