/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/power/charger/aw32001.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_charger_aw32001, CONFIG_DRIVER_CHARGER_LOG_LEVEL);

#define AW32001_POWERON_CONF     0x01U
#define AW32001_POWERON_CONF_CEB PBL_BIT(3)

#define AW32001_CHARGE_CURRENT          0x02U
#define AW32001_CHARGE_CURRENT_ICC_MASK PBL_GENMASK(5, 0)

#define AW32001_CHARGE_VOLTAGE               0x04U
#define AW32001_CHARGE_VOLTAGE_VBAT_REG_MASK PBL_GENMASK(7, 2)

#define AW32001_TIMER_CTRL               0x05U
#define AW32001_TIMER_CTRL_WATCHDOG_MASK PBL_GENMASK(6, 5)

#define AW32001_SYS_STATUS               0x08U
#define AW32001_SYS_STATUS_PG            PBL_BIT(1)
#define AW32001_SYS_STATUS_CHG_STAT_MASK PBL_GENMASK(4, 3)
#define AW32001_CHG_STAT_PRECHARGE       1U
#define AW32001_CHG_STAT_CHARGE          2U
#define AW32001_CHG_STAT_DONE            3U

// Charge current from 8 to 512 mA in 8 mA steps
#define ICC_MIN_UA  8000U
#define ICC_MAX_UA  512000U
#define ICC_STEP_UA 8000U

// Charge voltage from 3.6 to 4.545 V in 15 mV steps
#define VBAT_REG_MIN_UV  3600000U
#define VBAT_REG_MAX_UV  4545000U
#define VBAT_REG_STEP_UV 15000U

#define DEBOUNCE_MS 200U

static const struct pbl_charger_aw32001 *prv_chg(const struct pbl_charger *charger) {
  return PBL_CONTAINER_OF(charger, const struct pbl_charger_aw32001, charger);
}

static int prv_is_online(const struct pbl_charger *charger, bool *online) {
  uint8_t val;
  int ret;

  ret = pbl_i2c_reg_read_byte(&prv_chg(charger)->i2c, AW32001_SYS_STATUS, &val);
  if (ret != 0) {
    return ret;
  }

  *online = (val & AW32001_SYS_STATUS_PG) != 0U;

  return 0;
}

static int prv_get_status(const struct pbl_charger *charger, enum pbl_charger_status *status) {
  uint8_t val;
  int ret;

  ret = pbl_i2c_reg_read_byte(&prv_chg(charger)->i2c, AW32001_SYS_STATUS, &val);
  if (ret != 0) {
    return ret;
  }

  switch (PBL_FIELD_GET(AW32001_SYS_STATUS_CHG_STAT_MASK, val)) {
    case AW32001_CHG_STAT_PRECHARGE:
      *status = PBL_CHARGER_STATUS_TRICKLE;
      break;
    // Constant current or voltage: it does not tell them apart
    case AW32001_CHG_STAT_CHARGE:
      *status = PBL_CHARGER_STATUS_CONSTANT_CURRENT;
      break;
    case AW32001_CHG_STAT_DONE:
      *status = PBL_CHARGER_STATUS_FULL;
      break;
    default:
      *status = PBL_CHARGER_STATUS_UNKNOWN;
      break;
  }

  return 0;
}

static int prv_get_measurements(const struct pbl_charger *charger,
                                struct pbl_charger_measurements *meas) {
  int32_t uv;
  int ret;

  ret = pbl_adc_read(&prv_chg(charger)->vbat, &uv);
  if (ret != 0) {
    return ret;
  }

  meas->voltage_mv = uv / 1000;
  meas->current_ua = 0;
  meas->temp_mc = 0;

  return 0;
}

static int prv_enable(const struct pbl_charger *charger, bool enable) {
  return pbl_i2c_reg_update_byte(&prv_chg(charger)->i2c, AW32001_POWERON_CONF,
                                 AW32001_POWERON_CONF_CEB, enable ? 0U : AW32001_POWERON_CONF_CEB);
}

static void prv_debounced(struct pbl_work *work) {
  struct pbl_charger_aw32001_data *data =
      PBL_CONTAINER_OF(work, struct pbl_charger_aw32001_data, debounce.work);

  pbl_charger_report_online_changed(&data->chg->charger);
}

static void prv_vbus_edge(void *arg) {
  const struct pbl_charger_aw32001 *chg = arg;

  (void)pbl_delayed_work_reschedule(&pbl_sys_workq_high, &chg->data->debounce,
                                    PBL_MSEC(DEBOUNCE_MS));
}

static int prv_vbus_init(const struct pbl_charger_aw32001 *chg) {
  struct pbl_irq_spec irq;
  int ret;

  ret = pbl_gpio_configure(&chg->vbus, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gpio_to_irq(&chg->vbus, PBL_IRQ_TYPE_EDGE_BOTH, &irq);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&irq, prv_vbus_edge, (void *)chg);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_enable(&irq);
}

static int prv_setup(const struct pbl_charger_aw32001 *chg) {
  const uint32_t icc_ua = chg->battery->constant_charge_current_ua;
  const uint32_t vbat_uv = chg->battery->constant_charge_voltage_uv;
  int ret;

  if (icc_ua < ICC_MIN_UA || icc_ua > ICC_MAX_UA) {
    PBL_LOG_ERR("Invalid charge current: %d uA", (int)icc_ua);
    return -EINVAL;
  }

  if (vbat_uv < VBAT_REG_MIN_UV || vbat_uv > VBAT_REG_MAX_UV) {
    PBL_LOG_ERR("Invalid charge voltage: %d uV", (int)vbat_uv);
    return -EINVAL;
  }

  // Its watchdog, unless disabled, brings the reset values back
  ret =
      pbl_i2c_reg_update_byte(&chg->i2c, AW32001_TIMER_CTRL, AW32001_TIMER_CTRL_WATCHDOG_MASK, 0U);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_i2c_reg_update_byte(
      &chg->i2c, AW32001_CHARGE_CURRENT, AW32001_CHARGE_CURRENT_ICC_MASK,
      PBL_FIELD_PREP(AW32001_CHARGE_CURRENT_ICC_MASK, (icc_ua - ICC_MIN_UA) / ICC_STEP_UA));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_i2c_reg_update_byte(&chg->i2c, AW32001_CHARGE_VOLTAGE,
                                AW32001_CHARGE_VOLTAGE_VBAT_REG_MASK,
                                PBL_FIELD_PREP(AW32001_CHARGE_VOLTAGE_VBAT_REG_MASK,
                                               (vbat_uv - VBAT_REG_MIN_UV) / VBAT_REG_STEP_UV));
  if (ret != 0) {
    return ret;
  }

  return prv_enable(&chg->charger, true);
}

static int prv_init(const struct pbl_charger *charger) {
  const struct pbl_charger_aw32001 *chg = prv_chg(charger);
  int ret;

  chg->data->chg = chg;
  pbl_delayed_work_init(&chg->data->debounce, prv_debounced);

  ret = prv_setup(chg);
  if (ret != 0) {
    PBL_LOG_ERR("Setup failed (%d)", ret);
    return ret;
  }

  if (!pbl_gpio_is_connected(&chg->vbus)) {
    return 0;
  }

  return prv_vbus_init(chg);
}

const struct pbl_charger_ops pbl_charger_aw32001_ops = {
  .init = prv_init,
  .is_online = prv_is_online,
  .get_status = prv_get_status,
  .get_measurements = prv_get_measurements,
  .enable = prv_enable,
};

#include PBL_DT_INSTANCES(awinic_aw32001)
