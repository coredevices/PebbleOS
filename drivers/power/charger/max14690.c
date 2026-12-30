/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/power/charger/max14690.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_charger_max14690, CONFIG_DRIVER_CHARGER_LOG_LEVEL);

#define MAX14690_STATUS_A              0x02U
#define MAX14690_STATUS_A_CHGSTAT_MASK PBL_GENMASK(2, 0)
#define MAX14690_CHGSTAT_PRECHARGE     2U
#define MAX14690_CHGSTAT_FAST_CC       3U
#define MAX14690_CHGSTAT_FAST_CV       4U
#define MAX14690_CHGSTAT_MAINTAIN      5U
#define MAX14690_CHGSTAT_DONE          6U

#define MAX14690_STATUS_B       0x03U
#define MAX14690_STATUS_B_USBOK PBL_BIT(3)

// Cleared on read
#define MAX14690_INT_A 0x05U
#define MAX14690_INT_B 0x06U

#define MAX14690_INT_MASK_A       0x07U
#define MAX14690_INT_MASK_A_USBOK PBL_BIT(3)
#define MAX14690_INT_MASK_B       0x08U

#define MAX14690_CHG_CNTL_A               0x0AU
#define MAX14690_CHG_CNTL_A_CHGEN         PBL_BIT(0)
#define MAX14690_CHG_CNTL_A_BATREG_MASK   PBL_GENMASK(3, 1)
#define MAX14690_CHG_CNTL_A_BATRECHG_MASK PBL_GENMASK(5, 4)
#define MAX14690_CHG_CNTL_A_RECHG         PBL_BIT(6)
#define MAX14690_CHG_CNTL_A_AUTOSTOP      PBL_BIT(7)

#define MAX14690_CHG_CNTL_B            0x0BU
#define MAX14690_CHG_CNTL_B_DONE_MASK  PBL_GENMASK(1, 0)
#define MAX14690_CHG_CNTL_B_IPCHG_MASK PBL_GENMASK(3, 2)
#define MAX14690_CHG_CNTL_B_VPCHG_MASK PBL_GENMASK(6, 4)

// Pre-charge and termination currents, in percent of the fast-charge current
#define CHG_PCT_DEFAULT 10U

// Pre-charge threshold from 2.10 to 3.15 V in 150 mV steps
#define VPCHG_MIN_MV     2100U
#define VPCHG_MAX_MV     3150U
#define VPCHG_STEP_MV    150U
#define VPCHG_DEFAULT_MV 3000U

// Maintain charge for 15 min, fast charge for up to 300 min, precharge for up to 30 min
#define MAX14690_CH_TMR       0x0CU
#define MAX14690_CH_TMR_VALUE 0x18U

// Charge voltage from 4.05 to 4.35 V in 50 mV steps
#define BATREG_MIN_MV  4050U
#define BATREG_MAX_MV  4350U
#define BATREG_STEP_MV 50U
#define BATREG_KICK_MV 4350U

// MON gives the battery divided by 3, settled after the capacitance on the line charges
#define MON_DIVIDER   3U
#define MON_SETTLE_US 200U

#define DEBOUNCE_MS 1000U

static const struct pbl_charger_max14690 *prv_chg(const struct pbl_charger *charger) {
  return PBL_CONTAINER_OF(charger, const struct pbl_charger_max14690, charger);
}

static const struct pbl_mfd_max14690 *prv_pmic(const struct pbl_charger_max14690 *chg) {
  return pbl_mfd_max14690_from_cell(&chg->charger.dev);
}

static int prv_read(const struct pbl_charger_max14690 *chg, uint8_t reg, uint8_t *val) {
  return pbl_mfd_max14690_read(prv_pmic(chg), reg, val);
}

static int prv_write(const struct pbl_charger_max14690 *chg, uint8_t reg, uint8_t val) {
  return pbl_mfd_max14690_update(prv_pmic(chg), reg, 0xFFU, val);
}

static uint8_t prv_chg_cntl_a(uint32_t batreg_mv, bool enable) {
  return MAX14690_CHG_CNTL_A_AUTOSTOP | MAX14690_CHG_CNTL_A_RECHG |
         PBL_FIELD_PREP(MAX14690_CHG_CNTL_A_BATREG_MASK,
                        (batreg_mv - BATREG_MIN_MV) / BATREG_STEP_MV) |
         (enable ? MAX14690_CHG_CNTL_A_CHGEN : 0U);
}

// With the charger connected and the battery within the recharge threshold of the charge voltage,
// the charger may go to charge complete, likely with a battery of high internal resistance. A
// restart at a higher charge voltage brings it back to charging, before the right one is set.
static int prv_configure(const struct pbl_charger_max14690 *chg) {
  const uint32_t batreg_mv = chg->battery->constant_charge_voltage_uv / 1000U;
  const bool enable = chg->data->enabled;
  int ret;

  if (enable) {
    ret = prv_write(chg, MAX14690_CHG_CNTL_A, prv_chg_cntl_a(BATREG_KICK_MV, false));
    if (ret != 0) {
      return ret;
    }

    ret = prv_write(chg, MAX14690_CHG_CNTL_A, prv_chg_cntl_a(BATREG_KICK_MV, true));
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_write(chg, MAX14690_CHG_CNTL_A, prv_chg_cntl_a(batreg_mv, enable));
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(chg, MAX14690_CHG_CNTL_B, chg->data->chg_cntl_b);
  if (ret != 0) {
    return ret;
  }

  return prv_write(chg, MAX14690_CH_TMR, MAX14690_CH_TMR_VALUE);
}

static int prv_clear_interrupts(const struct pbl_charger_max14690 *chg) {
  uint8_t val;
  int ret;

  ret = prv_read(chg, MAX14690_INT_A, &val);
  if (ret != 0) {
    return ret;
  }

  return prv_read(chg, MAX14690_INT_B, &val);
}

static int prv_is_online(const struct pbl_charger *charger, bool *online) {
  uint8_t val;
  int ret;

  ret = prv_read(prv_chg(charger), MAX14690_STATUS_B, &val);
  if (ret != 0) {
    return ret;
  }

  *online = (val & MAX14690_STATUS_B_USBOK) != 0U;

  return 0;
}

static void prv_debounced(struct pbl_work *work) {
  struct pbl_charger_max14690_data *data =
      PBL_CONTAINER_OF(work, struct pbl_charger_max14690_data, debounce.work);
  const struct pbl_charger_max14690 *chg = data->chg;
  bool online = false;
  int ret;

  pbl_mutex_lock(&chg->charger.state->lock, PBL_FOREVER);
  ret = prv_is_online(&chg->charger, &online);
  if (ret == 0 && online) {
    ret = prv_configure(chg);
  }
  pbl_mutex_unlock(&chg->charger.state->lock);

  if (ret != 0) {
    PBL_LOG_ERR("Charger update failed (%d)", ret);
  }

  PBL_LOG_DBG("External power %s", online ? "present" : "absent");

  pbl_charger_report_online_changed(&chg->charger);
}

static void prv_interrupt_work(void *arg) {
  const struct pbl_charger_max14690 *chg = arg;
  int ret;

  ret = prv_clear_interrupts(chg);
  if (ret != 0) {
    PBL_LOG_ERR("Interrupt clear failed (%d)", ret);
  }

  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &chg->data->debounce, PBL_MSEC(DEBOUNCE_MS));
}

static void prv_isr(void *arg) {
  pbl_sys_work_call_from_isr(prv_interrupt_work, arg);
}

static const uint8_t s_chg_pcts[] = {5U, 10U, 20U, 30U};

// The highest supported ratio not above @p ua, or the lowest one, 10% when the battery gives none
static uint8_t prv_chg_pct_code(uint32_t ua, uint32_t fast_ua) {
  const uint32_t pct = (ua == 0U) ? CHG_PCT_DEFAULT : (uint32_t)((uint64_t)ua * 100U / fast_ua);
  uint8_t code = 0U;

  for (uint8_t i = 1U; i < PBL_ARRAY_SIZE(s_chg_pcts); i++) {
    if (s_chg_pcts[i] <= pct) {
      code = i;
    }
  }

  return code;
}

static int prv_chg_cntl_b(const struct pbl_charger_max14690 *chg, uint8_t *val) {
  const struct pbl_battery *bat = chg->battery;
  const uint32_t vpchg_mv =
      (bat->precharge_voltage_uv == 0U) ? VPCHG_DEFAULT_MV : bat->precharge_voltage_uv / 1000U;

  if (chg->fast_charge_ua == 0U) {
    return -EINVAL;
  }

  if (bat->constant_charge_current_ua != 0U &&
      chg->fast_charge_ua > bat->constant_charge_current_ua) {
    PBL_LOG_ERR("Fast charge of %d uA above the battery's %d uA", (int)chg->fast_charge_ua,
                (int)bat->constant_charge_current_ua);
    return -EINVAL;
  }

  if (vpchg_mv < VPCHG_MIN_MV || vpchg_mv > VPCHG_MAX_MV) {
    PBL_LOG_ERR("Invalid pre-charge voltage: %d mV", (int)vpchg_mv);
    return -EINVAL;
  }

  *val = PBL_FIELD_PREP(MAX14690_CHG_CNTL_B_VPCHG_MASK, (vpchg_mv - VPCHG_MIN_MV) / VPCHG_STEP_MV) |
         PBL_FIELD_PREP(MAX14690_CHG_CNTL_B_IPCHG_MASK,
                        prv_chg_pct_code(bat->precharge_current_ua, chg->fast_charge_ua)) |
         PBL_FIELD_PREP(MAX14690_CHG_CNTL_B_DONE_MASK,
                        prv_chg_pct_code(bat->charge_term_current_ua, chg->fast_charge_ua));

  return 0;
}

static int prv_init(const struct pbl_charger *charger) {
  const struct pbl_charger_max14690 *chg = prv_chg(charger);
  const uint32_t batreg_mv = chg->battery->constant_charge_voltage_uv / 1000U;
  int ret;

  if (batreg_mv < BATREG_MIN_MV || batreg_mv > BATREG_MAX_MV ||
      (batreg_mv - BATREG_MIN_MV) % BATREG_STEP_MV != 0U) {
    PBL_LOG_ERR("Invalid charge voltage: %d mV", (int)batreg_mv);
    return -EINVAL;
  }

  ret = prv_chg_cntl_b(chg, &chg->data->chg_cntl_b);
  if (ret != 0) {
    return ret;
  }

  chg->data->chg = chg;
  chg->data->enabled = true;
  pbl_delayed_work_init(&chg->data->debounce, prv_debounced);

  ret = pbl_pinctrl_select_state(&chg->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_mfd_max14690_mon_select(prv_pmic(chg), PBL_MFD_MAX14690_MON_OFF, MON_DIVIDER);
  if (ret != 0) {
    return ret;
  }

  ret = prv_configure(chg);
  if (ret != 0) {
    PBL_LOG_ERR("Setup failed (%d)", ret);
    return ret;
  }

  ret = prv_write(chg, MAX14690_INT_MASK_A, MAX14690_INT_MASK_A_USBOK);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(chg, MAX14690_INT_MASK_B, 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_clear_interrupts(chg);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&chg->irq, prv_isr, (void *)chg);
  if (ret != 0) {
    PBL_LOG_ERR("Could not request the interrupt (%d)", ret);
    return ret;
  }

  return pbl_intc_enable(&chg->irq);
}

static int prv_get_status(const struct pbl_charger *charger, enum pbl_charger_status *status) {
  uint8_t val;
  int ret;

  ret = prv_read(prv_chg(charger), MAX14690_STATUS_A, &val);
  if (ret != 0) {
    return ret;
  }

  switch (PBL_FIELD_GET(MAX14690_STATUS_A_CHGSTAT_MASK, val)) {
    case MAX14690_CHGSTAT_PRECHARGE:
      *status = PBL_CHARGER_STATUS_TRICKLE;
      break;
    case MAX14690_CHGSTAT_FAST_CC:
      *status = PBL_CHARGER_STATUS_CONSTANT_CURRENT;
      break;
    case MAX14690_CHGSTAT_FAST_CV:
    case MAX14690_CHGSTAT_MAINTAIN:
      *status = PBL_CHARGER_STATUS_CONSTANT_VOLTAGE;
      break;
    case MAX14690_CHGSTAT_DONE:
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
  const struct pbl_charger_max14690 *chg = prv_chg(charger);
  int32_t uv = 0;
  int ret;

  ret = pbl_mfd_max14690_mon_select(prv_pmic(chg), PBL_MFD_MAX14690_MON_BAT, MON_DIVIDER);
  if (ret != 0) {
    return ret;
  }

  pbl_busy_wait_us(MON_SETTLE_US);
  ret = pbl_adc_read(&chg->mon, &uv);

  // MON draws from the battery while it gives it
  (void)pbl_mfd_max14690_mon_select(prv_pmic(chg), PBL_MFD_MAX14690_MON_OFF, MON_DIVIDER);
  if (ret != 0) {
    return ret;
  }

  meas->voltage_mv = (int32_t)(((int64_t)uv * MON_DIVIDER) / 1000);
  meas->current_ua = 0;
  meas->temp_mc = 0;

  return 0;
}

static int prv_enable(const struct pbl_charger *charger, bool enable) {
  const struct pbl_charger_max14690 *chg = prv_chg(charger);
  int ret;

  ret = pbl_mfd_max14690_update(prv_pmic(chg), MAX14690_CHG_CNTL_A, MAX14690_CHG_CNTL_A_CHGEN,
                                enable ? MAX14690_CHG_CNTL_A_CHGEN : 0U);
  if (ret != 0) {
    return ret;
  }

  chg->data->enabled = enable;

  return 0;
}

const struct pbl_charger_ops pbl_charger_max14690_ops = {
  .init = prv_init,
  .is_online = prv_is_online,
  .get_status = prv_get_status,
  .get_measurements = prv_get_measurements,
  .enable = prv_enable,
};

#include PBL_DT_INSTANCES(maxim_max14690_charger)
