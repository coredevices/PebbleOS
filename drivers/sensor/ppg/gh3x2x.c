/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/ppg/gh3x2x.h>
#include <pbl/drivers/sensor/ppg/gh3x2x_regs.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_ppg_gh3x2x, CONFIG_DRIVER_SENSOR_PPG_LOG_LEVEL);

#define GH3X2X_NUM_LED_DRIVERS 2U
#define GH3X2X_OSC_HZ          32000U
#define GH3X2X_SR_MULT_MAX     256U
#define GH3X2X_FIFO_WORDS      800U
#define GH3X2X_WATERMARK_MIN   3U
#define GH3X2X_RESET_ASSERT_MS 1U
#define GH3X2X_RESET_DELAY_MS  30U
#define GH3X2X_WAKEUP_US       500U
#define GH3X2X_SLEEP_US        50U
#define GH3X2X_DRV_CODE_MAX    255U
#define GH3X2X_WORD_SIZE       4U
#define GH3X2X_SAMPLE_SIZE     3U
#define GH3X2X_NO_POS          UINT8_MAX

/* Amperes per code: 900 mV / (2^23 * gain) * 1e-6, with the gain in units of 5 kohm. */
#define GH3X2X_OHM_UNIT  5000U
#define GH3X2X_SCALE_NUM 90
#define GH3X2X_SCALE_DEN 4194304
#define GH3X2X_SCALE_EXP (-6)

#define GH3X2X_CHAN(_type, _mod, _idx, _ohm)                                         \
  PBL_SENSOR_CHAN(_type, _mod, 0, PBL_SENSOR_FMT_S24_LE, GH3X2X_SCALE_NUM,           \
                  GH3X2X_SCALE_DEN *((_ohm) / GH3X2X_OHM_UNIT), GH3X2X_SCALE_EXP, 0, \
                  .idx = (_idx))

static const int32_t s_gains_ohm[] = {
  10000,  25000,   50000,   75000,   100000,  250000,  500000,
  750000, 1000000, 1250000, 1500000, 1750000, 2000000,
};

static const uint32_t s_led_fs_ua[] = {25000U, 50000U, 100000U, 200000U};

static const struct pbl_gh3x2x_reg s_regs[] = {
  {GH3X2X_SAMPLE_RATE, 0x001F},
  {GH3X2X_DATA_CTRL0, 0x0005},
  {GH3X2X_FIFO_WATERMARK, 0x00A0},
  {GH3X2X_WAKEUP_TIMER, 0x000D},
  {GH3X2X_PAD_CTRL0, 0x5477},
  {GH3X2X_PAD_CTRL1, 0x5555},
  {GH3X2X_SLOT_SEQ(0), 0x0100},
  {GH3X2X_SLOT_SEQ(2), 0x0302},
  {GH3X2X_SLOT_SEQ(4), 0x0504},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL3), 0x0D13},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL4), 0x4455},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL10), 0x0019},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL12), 0x0CBF},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL0), 0x2744},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL1), 0x0001},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL3), 0x0E14},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL4), 0x4441},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL5), 0x0002},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL10), 0x0400},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL11), 0x0219},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL12), 0x197F},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL0), 0x2744},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL1), 0x0001},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL3), 0x0D14},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL4), 0x4441},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL5), 0x0002},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL10), 0x0219},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL12), 0x197F},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL0), 0x2744},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL1), 0x0001},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL3), 0x0C10},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL4), 0x4442},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL5), 0x0002},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL10), 0x020C},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL0), 0x2744},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL1), 0x0001},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL3), 0x0000},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL4), 0x4442},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL5), 0x0002},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL10), 0x0400},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL0), 0xC704},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL1), 0x0001},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL3), 0x0C10},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL4), 0x4442},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL5), 0x0002},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL8), 0x0003},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL10), 0x020C},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_TIMER(0), 0x0123},
  {GH3X2X_SLOT_TIMER(1), 0x0172},
  {GH3X2X_SLOT_TIMER(2), 0x0172},
  {GH3X2X_SLOT_TIMER(3), 0x00E8},
  {GH3X2X_SLOT_TIMER(4), 0x006A},
  {GH3X2X_SLOT_TIMER(5), 0x00E8},
  {GH3X2X_AFE_CTRL0, 0x1020},
  {GH3X2X_LED_AGC_CTRL(0), 0x0A00},
  {GH3X2X_LED_AGC_CTRL(1), 0xF530},
  {GH3X2X_LED_AGC_CTRL(2), 0x9388},
  {GH3X2X_LED_AGC_CTRL(3), 0xC45C},
  {GH3X2X_LED_AGC_CTRL(4), 0xA328},
  {GH3X2X_ADT_WEARON_CR, 0x0001},
  {GH3X2X_ADT_WEARON1_THU_L, 0x49F0},
  {GH3X2X_ADT_WEARON1_THU_H, 0x0082},
  {GH3X2X_ADT_WEARON1_THD_L, 0x49F0},
  {GH3X2X_ADT_WEARON1_THD_H, 0x0082},
  {GH3X2X_ADT_WEARON_PR, 0x0011},
  {GH3X2X_ADT_WEARON_CONFIRM_TIME, 0x0901},
  {GH3X2X_ADT_WEARON_LOGIC_SEL, 0x0102},
  {GH3X2X_ADT_WEAROFF_LOGIC_SEL, 0x0102},
  {GH3X2X_INT_CR2, 0x4F60},
  {GH3X2X_INT_PWR, 0x000A},
  {GH3X2X_INT_CTR, 0x00A1},
  {GH3X2X_OSC32K_TEMP, 0x0008},
  {GH3X2X_LED_FS, 0x0233},
  {GH3X2X_ECG_IA_AD0, 0x0400},
  {GH3X2X_ECG_IA_AD2, 0x3310},
  {GH3X2X_ECG_IA_AD3, 0x1101},
  {GH3X2X_EFUSE_CTRL, 0x0000},
};

static const struct pbl_gh3x2x_slot s_slots[] = {
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN, 0U, 0U, 0x3U},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_RED, 0U, 1U, 0x3U},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_IR, 0U, 0U, 0x3U},
  {PBL_SENSOR_PROXIMITY, PBL_SENSOR_MOD_NONE, 0U, 0U, 0x3U},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_NONE, 0U, PBL_GH3X2X_NO_LED, 0x3U},
};

static const struct pbl_gh3x2x_setup s_default_setup = {
  .regs = s_regs,
  .num_regs = PBL_ARRAY_SIZE(s_regs),
  .slots = s_slots,
  .num_slots = PBL_ARRAY_SIZE(s_slots),
};

/* The channels of the default setup, at the gains of its register table. */
const struct pbl_sensor_chan pbl_gh3x2x_chans[10] = {
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN, 0, 250000),
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN, 1, 250000),
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_RED, 0, 25000),
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_RED, 1, 100000),
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_IR, 0, 25000),
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_IR, 1, 100000),
  GH3X2X_CHAN(PBL_SENSOR_PROXIMITY, PBL_SENSOR_MOD_NONE, 0, 50000),
  GH3X2X_CHAN(PBL_SENSOR_PROXIMITY, PBL_SENSOR_MOD_NONE, 1, 100000),
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_NONE, 0, 50000),
  GH3X2X_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_NONE, 1, 100000),
};

static const int32_t s_led_avail[] = {0, 1, 0};

static const struct pbl_gh3x2x *prv_dev(const struct pbl_sensor *sensor) {
  return PBL_CONTAINER_OF(sensor, const struct pbl_gh3x2x, sensor);
}

static int prv_write(const struct pbl_gh3x2x *gh, uint16_t addr, uint16_t val) {
  const uint8_t buf[] = {addr >> 8, addr & 0xFFU, val >> 8, val & 0xFFU};

  return pbl_i2c_write(&gh->i2c, buf, sizeof(buf));
}

static int prv_read(const struct pbl_gh3x2x *gh, uint16_t addr, uint16_t *val) {
  const uint8_t wbuf[] = {addr >> 8, addr & 0xFFU};
  uint8_t rbuf[2];
  int ret;

  ret = pbl_i2c_write_read(&gh->i2c, wbuf, sizeof(wbuf), rbuf, sizeof(rbuf));
  if (ret != 0) {
    return ret;
  }

  *val = ((uint16_t)rbuf[0] << 8) | rbuf[1];

  return 0;
}

static int prv_update(const struct pbl_gh3x2x *gh, uint16_t addr, uint16_t mask, uint16_t val) {
  uint16_t reg;
  int ret;

  ret = prv_read(gh, addr, &reg);
  if (ret != 0) {
    return ret;
  }

  return prv_write(gh, addr, (reg & ~mask) | (val & mask));
}

static int prv_cmd(const struct pbl_gh3x2x *gh, uint8_t cmd) {
  const uint8_t buf[] = {GH3X2X_CMD_ADDR >> 8, GH3X2X_CMD_ADDR & 0xFFU, cmd};

  return pbl_i2c_write(&gh->i2c, buf, sizeof(buf));
}

static int prv_wakeup(const struct pbl_gh3x2x *gh) {
  int ret;

  ret = prv_cmd(gh, GH3X2X_CMD_WAKEUP);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_us(GH3X2X_WAKEUP_US);

  if (!gh->state->fifo_off) {
    return 0;
  }

  ret = prv_update(gh, GH3X2X_PMU_CTRL4, GH3X2X_PMU_CTRL4_FIFO_DIS, 0U);
  if (ret != 0) {
    return ret;
  }

  gh->state->fifo_off = false;

  // The FIFO block needs a sleep cycle to leave its pulsed mode
  ret = prv_cmd(gh, GH3X2X_CMD_SLEEP);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_us(GH3X2X_SLEEP_US);

  ret = prv_cmd(gh, GH3X2X_CMD_WAKEUP);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_us(2U * GH3X2X_WAKEUP_US);

  return 0;
}

static int prv_finish(const struct pbl_gh3x2x *gh, int ret) {
  int sleep_ret;

  if (!gh->state->sampling) {
    int fifo_ret =
        prv_update(gh, GH3X2X_PMU_CTRL4, GH3X2X_PMU_CTRL4_FIFO_DIS, GH3X2X_PMU_CTRL4_FIFO_DIS);

    if (fifo_ret == 0) {
      gh->state->fifo_off = true;
    } else if (ret == 0) {
      ret = fifo_ret;
    }
  }

  sleep_ret = prv_cmd(gh, GH3X2X_CMD_SLEEP);

  return (ret != 0) ? ret : sleep_ret;
}

static int prv_reset(const struct pbl_gh3x2x *gh) {
  int ret;

  gh->state->sampling = false;
  gh->state->fifo_off = false;

  if (!pbl_gpio_is_connected(&gh->reset)) {
    ret = prv_cmd(gh, GH3X2X_CMD_RESET);
    if (ret != 0) {
      return ret;
    }

    pbl_sleep_ms(GH3X2X_RESET_DELAY_MS);
    return 0;
  }

  ret = pbl_gpio_set(&gh->reset, true);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(GH3X2X_RESET_ASSERT_MS);

  ret = pbl_gpio_set(&gh->reset, false);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(GH3X2X_RESET_DELAY_MS);

  return 0;
}

static int prv_probe(const struct pbl_gh3x2x *gh) {
  uint16_t ready;
  uint16_t chip_id;
  int ret;

  ret = prv_wakeup(gh);
  if (ret != 0) {
    return -ENODEV;
  }

  ret = prv_read(gh, GH3X2X_READY, &ready);
  if ((ret != 0) || (ready != GH3X2X_READY_CODE)) {
    return -ENODEV;
  }

  ret = prv_read(gh, GH3X2X_CHIP_ID, &chip_id);
  if (ret != 0) {
    return ret;
  }

  PBL_LOG_DBG("chip id 0x%04" PRIx16, chip_id);

  return 0;
}

/* Channel number @p c of the setup: its slot and photodiode. */
static bool prv_chan_slot(const struct pbl_gh3x2x_state *state, uint8_t c, uint8_t *slot,
                          uint8_t *rx) {
  const struct pbl_gh3x2x_setup *setup = state->setup;

  for (uint8_t s = 0U; s < setup->num_slots; s++) {
    for (uint8_t r = 0U; r < PBL_GH3X2X_NUM_RX; r++) {
      if ((setup->slots[s].rx_mask & PBL_BIT(r)) == 0U) {
        continue;
      }

      if (c-- == 0U) {
        *slot = s;
        *rx = r;
        return true;
      }
    }
  }

  return false;
}

/* The channel number of @p spec, or -ENOTSUP. */
static int prv_find(const struct pbl_gh3x2x_state *state, struct pbl_sensor_chan_spec spec,
                    uint8_t *slot, uint8_t *rx) {
  for (uint8_t c = 0U; c < state->num_chans; c++) {
    const struct pbl_gh3x2x_slot *s;

    (void)prv_chan_slot(state, c, slot, rx);
    s = &state->setup->slots[*slot];
    if (s->type == spec.type && s->mod == spec.mod && (s->idx + *rx) == spec.idx) {
      return c;
    }
  }

  return -ENOTSUP;
}

static void prv_put_chan(const struct pbl_gh3x2x_state *state, uint8_t slot, uint8_t rx,
                         uint8_t pos, struct pbl_sensor_chan *chan) {
  const struct pbl_gh3x2x_slot *s = &state->setup->slots[slot];
  uint32_t ohm = (uint32_t)s_gains_ohm[state->gain_code[slot][rx]];

  *chan = (struct pbl_sensor_chan)GH3X2X_CHAN(s->type, s->mod, s->idx + rx, GH3X2X_OHM_UNIT);
  chan->offset = pos * GH3X2X_SAMPLE_SIZE;
  chan->scale_den = GH3X2X_SCALE_DEN * (int32_t)(ohm / GH3X2X_OHM_UNIT);
}

/* The descriptors of the sampled channels, at the gains in effect. */
static uint8_t prv_put_chans(const struct pbl_gh3x2x_state *state, struct pbl_sensor_chan *chans) {
  uint8_t n = 0U;

  for (uint8_t c = 0U; c < state->num_chans; c++) {
    uint8_t slot;
    uint8_t rx;

    if ((state->enabled & PBL_BIT(c)) == 0U) {
      continue;
    }

    (void)prv_chan_slot(state, c, &slot, &rx);
    prv_put_chan(state, slot, rx, n, &chans[n]);
    n++;
  }

  return n;
}

static int prv_read_setup(const struct pbl_gh3x2x *gh) {
  struct pbl_gh3x2x_state *state = gh->state;
  const struct pbl_gh3x2x_setup *setup = state->setup;
  uint16_t reg;
  int ret;

  ret = prv_read(gh, GH3X2X_SAMPLE_RATE, &reg);
  if (ret != 0) {
    return ret;
  }

  state->base_rate_hz = GH3X2X_OSC_HZ / (PBL_FIELD_GET(GH3X2X_SAMPLE_RATE_DIV, reg) + 1U);

  ret = prv_read(gh, GH3X2X_LED_FS, &reg);
  if (ret != 0) {
    return ret;
  }

  for (uint8_t led = 0U; led < GH3X2X_NUM_LED_DRIVERS; led++) {
    state->led_fs_ua[led] = s_led_fs_ua[PBL_FIELD_GET(GH3X2X_LED_FS_DRV(led), reg)];
  }

  state->num_chans = 0U;

  for (uint8_t slot = 0U; slot < setup->num_slots; slot++) {
    const struct pbl_gh3x2x_slot *s = &setup->slots[slot];

    ret = prv_read(gh, GH3X2X_SLOT_TIMER(slot), &state->slot_timers[slot]);
    if (ret != 0) {
      return ret;
    }

    ret = prv_read(gh, GH3X2X_SLOT_REG(slot, GH3X2X_SLOT_CTRL4), &reg);
    if (ret != 0) {
      return ret;
    }

    for (uint8_t rx = 0U; rx < PBL_GH3X2X_NUM_RX; rx++) {
      state->gain_code[slot][rx] = (uint8_t)PBL_MIN(PBL_FIELD_GET(GH3X2X_SLOT_CTRL4_GAIN(rx), reg),
                                                    PBL_ARRAY_SIZE(s_gains_ohm) - 1U);
    }

    if (s->led != PBL_GH3X2X_NO_LED) {
      ret = prv_read(gh, GH3X2X_SLOT_REG(slot, GH3X2X_SLOT_CTRL10 + 2U * s->led), &reg);
      if (ret != 0) {
        return ret;
      }

      state->drv_code[slot] = (uint8_t)PBL_FIELD_GET(GH3X2X_SLOT_CTRL_DRV_CODE, reg);
    }

    state->num_chans += (uint8_t)PBL_POPCOUNT(s->rx_mask);
  }

  state->enabled = (uint16_t)(PBL_BIT(state->num_chans) - 1U);

  return 0;
}

static int prv_init_awake(const struct pbl_gh3x2x *gh) {
  const struct pbl_gh3x2x_setup *setup = gh->state->setup;
  int ret;

  ret = prv_probe(gh);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(gh, GH3X2X_INT_STATUS, GH3X2X_INT_ALL);
  if (ret != 0) {
    return ret;
  }

  for (uint16_t i = 0U; i < setup->num_regs; i++) {
    ret = prv_write(gh, setup->regs[i].addr, setup->regs[i].val);
    if (ret != 0) {
      return ret;
    }
  }

  return prv_read_setup(gh);
}

/* Takes the samples of a FIFO read into frames, in place; returns the number of frames. */
static uint16_t prv_frames(const struct pbl_gh3x2x *gh, uint8_t *data, uint16_t num_words) {
  struct pbl_gh3x2x_state *state = gh->state;
  uint8_t *out = data;
  uint16_t frames = 0U;
  uint8_t next = 0U;

  for (uint16_t i = 0U; i < num_words; i++) {
    uint32_t word = pbl_get_be32(&data[i * GH3X2X_WORD_SIZE]);
    uint8_t slot = (uint8_t)PBL_FIELD_GET(GH3X2X_FIFO_SLOT, word);
    uint8_t rx = (uint8_t)PBL_FIELD_GET(GH3X2X_FIFO_RX, word);
    uint8_t pos = (slot < PBL_GH3X2X_MAX_SLOTS && rx < PBL_GH3X2X_NUM_RX) ? state->pos[slot][rx]
                                                                          : GH3X2X_NO_POS;
    int32_t value = (int32_t)PBL_FIELD_GET(GH3X2X_FIFO_DATA, word) - GH3X2X_FIFO_ZERO;

    // A frame missing samples is dropped
    if (pos != next) {
      next = 0U;
      if (pos != 0U) {
        continue;
      }
    }

    pbl_put_le24((uint32_t)value, &out[(frames * state->period + pos) * GH3X2X_SAMPLE_SIZE]);
    state->last[pos] = value;

    if (++next == state->period) {
      next = 0U;
      frames++;
      state->last_valid = true;
    }
  }

  return frames;
}

static void prv_drain(const struct pbl_gh3x2x *gh) {
  static const uint8_t fifo_addr[] = {GH3X2X_FIFO_ADDR >> 8, GH3X2X_FIFO_ADDR & 0xFFU};
  const struct pbl_sensor *sensor = &gh->sensor;
  struct pbl_gh3x2x_state *state = gh->state;
  uint64_t now_us = pbl_uptime_us();
  uint32_t interval_us = (state->sr_mult * PBL_USEC_PER_SEC) / state->base_rate_hz;
  uint16_t used;
  uint32_t remaining;
  int ret;

  if (state->period == 0U) {
    return;
  }

  ret = prv_read(gh, GH3X2X_INT_FIFO_USED, &used);
  if (ret != 0) {
    PBL_LOG_ERR("FIFO count read failed (%d)", ret);
    return;
  }

  remaining = (PBL_MIN(used, GH3X2X_FIFO_WORDS) / state->period) * state->period;

  while (remaining > 0U) {
    uint16_t size;
    uint8_t *buf = pbl_sensor_buf_alloc(sensor, &size);
    struct pbl_sensor_chan *chans = (struct pbl_sensor_chan *)buf;
    struct pbl_sensor_batch batch;
    uint8_t *data;
    uint8_t num_chans;
    uint16_t words;

    if (buf == nullptr) {
      return;
    }

    num_chans = prv_put_chans(state, chans);
    data = buf + num_chans * sizeof(struct pbl_sensor_chan);
    words = (uint16_t)PBL_MIN(
        remaining, ((size - (data - buf)) / (state->period * GH3X2X_WORD_SIZE)) * state->period);

    ret =
        pbl_i2c_write_read(&gh->i2c, fifo_addr, sizeof(fifo_addr), data, words * GH3X2X_WORD_SIZE);
    if (ret != 0) {
      PBL_LOG_ERR("FIFO read failed (%d)", ret);
      pbl_sensor_buf_free(sensor, buf);
      return;
    }

    remaining -= words;

    batch = (struct pbl_sensor_batch){
      .data = data,
      .chans = chans,
      .num_chans = num_chans,
      .stride = (uint8_t)(num_chans * GH3X2X_SAMPLE_SIZE),
      .num_frames = prv_frames(gh, data, words),
      .timestamp_us = now_us - (remaining / state->period) * interval_us,
      .interval_us = interval_us,
    };

    if (batch.num_frames == 0U) {
      pbl_sensor_buf_free(sensor, buf);
      continue;
    }

    pbl_sensor_report(sensor, &batch);
  }
}

static void prv_irq_work(void *data) {
  const struct pbl_gh3x2x *gh = data;
  uint16_t status;
  int ret;

  pbl_sensor_lock(&gh->sensor);

  ret = prv_wakeup(gh);
  if (ret != 0) {
    PBL_LOG_ERR("Wakeup failed (%d)", ret);
    pbl_sensor_unlock(&gh->sensor);
    return;
  }

  ret = prv_read(gh, GH3X2X_INT_STATUS, &status);
  if (ret == 0) {
    ret = prv_write(gh, GH3X2X_INT_STATUS, status);
  }

  if (ret != 0) {
    PBL_LOG_ERR("Interrupt status access failed (%d)", ret);
  } else {
    if (status & GH3X2X_INT_CHIP_RESET) {
      PBL_LOG_WRN("Unexpected chip reset");
    }

    if (gh->state->sampling && (status & (GH3X2X_INT_FIFO_WATERMARK | GH3X2X_INT_FIFO_FULL))) {
      prv_drain(gh);
    }
  }

  (void)prv_finish(gh, 0);

  pbl_sensor_unlock(&gh->sensor);
}

static void prv_irq_handler(void *arg) {
  pbl_sys_work_call_high_from_isr(prv_irq_work, arg);
}

static int prv_init_irq(const struct pbl_gh3x2x *gh) {
  int ret;

  ret = pbl_gpio_configure(&gh->irq_input, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&gh->irq, prv_irq_handler, (void *)gh);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_enable(&gh->irq);
}

static int prv_init(const struct pbl_sensor *sensor) {
  const struct pbl_gh3x2x *gh = prv_dev(sensor);
  struct pbl_gh3x2x_state *state = gh->state;
  int ret;

  state->setup = &s_default_setup;
  state->latency_us = PBL_SENSOR_LATENCY_NONE;

  if (pbl_gpio_is_connected(&gh->reset)) {
    ret = pbl_gpio_configure(&gh->reset, PBL_GPIO_OUTPUT_INACTIVE);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_reset(gh);
  if (ret != 0) {
    return ret;
  }

  ret = prv_finish(gh, prv_init_awake(gh));
  if (ret != 0) {
    return ret;
  }

  PBL_LOG_DBG("base rate %" PRIu32 " Hz", state->base_rate_hz);

  return prv_init_irq(gh);
}

static int prv_write_sequence(const struct pbl_gh3x2x *gh, const uint8_t *seq, uint8_t len) {
  int ret;

  for (uint8_t pos = 0U; pos < PBL_GH3X2X_MAX_SLOTS; pos += 2U) {
    uint8_t even = (pos < len) ? seq[pos] : GH3X2X_SLOT_SEQ_END;
    uint8_t odd = ((pos + 1U) < len) ? seq[pos + 1U] : GH3X2X_SLOT_SEQ_END;

    ret = prv_write(
        gh, GH3X2X_SLOT_SEQ(pos),
        PBL_FIELD_PREP(GH3X2X_SLOT_SEQ_EVEN, even) | PBL_FIELD_PREP(GH3X2X_SLOT_SEQ_ODD, odd));
    if (ret != 0) {
      return ret;
    }
  }

  for (uint8_t pos = 0U; pos < len; pos++) {
    ret = prv_write(gh, GH3X2X_SLOT_TIMER(pos), gh->state->slot_timers[seq[pos]]);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

/* Sets the enabled channels up, and the frame layout. */
static int prv_configure(const struct pbl_gh3x2x *gh) {
  struct pbl_gh3x2x_state *state = gh->state;
  uint8_t rx_mask[PBL_GH3X2X_MAX_SLOTS] = {};
  uint8_t seq[PBL_GH3X2X_MAX_SLOTS];
  uint8_t len = 0U;
  uint16_t slot_en = 0U;
  uint32_t watermark;
  int ret;

  memset(state->pos, GH3X2X_NO_POS, sizeof(state->pos));
  state->period = 0U;
  state->last_valid = false;

  for (uint8_t c = 0U; c < state->num_chans; c++) {
    uint8_t slot;
    uint8_t rx;

    (void)prv_chan_slot(state, c, &slot, &rx);
    if (state->enabled & PBL_BIT(c)) {
      rx_mask[slot] |= PBL_BIT(rx);
    }
  }

  for (uint8_t slot = 0U; slot < state->setup->num_slots; slot++) {
    uint16_t ctrl0 = PBL_FIELD_PREP(GH3X2X_SLOT_CTRL0_SR_MULT, state->sr_mult - 1U);

    for (uint8_t rx = 0U; rx < PBL_GH3X2X_NUM_RX; rx++) {
      if (rx_mask[slot] & PBL_BIT(rx)) {
        ctrl0 |= GH3X2X_SLOT_CTRL0_RX_EN(rx);
        state->pos[slot][rx] = state->period++;
      }
    }

    if (rx_mask[slot] != 0U) {
      ctrl0 |= GH3X2X_SLOT_CTRL0_FIFO_EN;
      slot_en |= PBL_BIT(slot);
      seq[len++] = slot;
    }

    ret = prv_update(
        gh, GH3X2X_SLOT_REG(slot, GH3X2X_SLOT_CTRL0),
        GH3X2X_SLOT_CTRL0_RX_EN_ALL | GH3X2X_SLOT_CTRL0_FIFO_EN | GH3X2X_SLOT_CTRL0_SR_MULT, ctrl0);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_write_sequence(gh, seq, len);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(gh, GH3X2X_SLOT_EN, slot_en);
  if (ret != 0) {
    return ret;
  }

  watermark = PBL_CLAMP((uint32_t)state->batch * state->period, GH3X2X_WATERMARK_MIN,
                        GH3X2X_FIFO_WORDS / 2U);

  return prv_write(gh, GH3X2X_FIFO_WATERMARK, (uint16_t)watermark);
}

static uint16_t prv_batch_max(const struct pbl_gh3x2x_state *state) {
  uint8_t period = (uint8_t)PBL_POPCOUNT(state->enabled);

  return (uint16_t)((GH3X2X_FIFO_WORDS / 2U) / PBL_MAX(period, 1U));
}

/* Stops sampling, reporting what was sampled, then starts again as the attributes say. */
static int prv_apply_awake(const struct pbl_gh3x2x *gh) {
  struct pbl_gh3x2x_state *state = gh->state;
  uint32_t interval_us;
  int ret;

  if (state->sampling) {
    prv_drain(gh);

    ret = prv_update(gh, GH3X2X_CTRL, GH3X2X_CTRL_SAMPLE_EN, 0U);
    if (ret != 0) {
      return ret;
    }

    state->sampling = false;
  }

  if (state->sr_mult == 0U || state->latency_us < 0 || state->enabled == 0U) {
    return 0;
  }

  interval_us = (state->sr_mult * PBL_USEC_PER_SEC) / state->base_rate_hz;
  state->batch = pbl_sensor_latency_to_frames(state->latency_us, interval_us, prv_batch_max(state));

  ret = prv_configure(gh);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(gh, GH3X2X_INT_STATUS, GH3X2X_INT_ALL);
  if (ret != 0) {
    return ret;
  }

  ret = prv_update(gh, GH3X2X_CTRL, GH3X2X_CTRL_SAMPLE_EN, GH3X2X_CTRL_SAMPLE_EN);
  if (ret != 0) {
    return ret;
  }

  state->sampling = true;

  return 0;
}

static int prv_apply(const struct pbl_gh3x2x *gh) {
  int ret;

  ret = prv_wakeup(gh);
  if (ret != 0) {
    return ret;
  }

  return prv_finish(gh, prv_apply_awake(gh));
}

/* Reports what was sampled before a setting changes, then writes it. */
static int prv_set_reg(const struct pbl_gh3x2x *gh, uint16_t addr, uint16_t mask, uint16_t val) {
  int ret;

  ret = prv_wakeup(gh);
  if (ret != 0) {
    return ret;
  }

  if (gh->state->sampling) {
    prv_drain(gh);
  }

  return prv_finish(gh, prv_update(gh, addr, mask, val));
}

static int prv_set_led(const struct pbl_gh3x2x *gh, uint8_t slot, int32_t *val) {
  struct pbl_gh3x2x_state *state = gh->state;
  uint8_t led = state->setup->slots[slot].led;
  uint32_t fs = state->led_fs_ua[led];
  uint32_t code = (uint32_t)PBL_MIN(((uint64_t)PBL_MAX(*val, 0) * GH3X2X_DRV_CODE_MAX) / fs,
                                    GH3X2X_DRV_CODE_MAX);
  int ret;

  ret = prv_set_reg(gh, GH3X2X_SLOT_REG(slot, GH3X2X_SLOT_CTRL10 + 2U * led),
                    GH3X2X_SLOT_CTRL_DRV_CODE, (uint16_t)code);
  if (ret != 0) {
    return ret;
  }

  state->drv_code[slot] = (uint8_t)code;
  *val = (int32_t)((code * fs + GH3X2X_DRV_CODE_MAX - 1U) / GH3X2X_DRV_CODE_MAX);

  return 0;
}

static int prv_set_gain(const struct pbl_gh3x2x *gh, uint8_t slot, uint8_t rx, int32_t *val) {
  uint8_t code = 0U;
  int ret;

  while ((code + 1U) < PBL_ARRAY_SIZE(s_gains_ohm) && s_gains_ohm[code + 1U] <= *val) {
    code++;
  }

  ret = prv_set_reg(gh, GH3X2X_SLOT_REG(slot, GH3X2X_SLOT_CTRL4), GH3X2X_SLOT_CTRL4_GAIN(rx),
                    (uint16_t)(code << (4U * rx)));
  if (ret != 0) {
    return ret;
  }

  gh->state->gain_code[slot][rx] = code;
  *val = s_gains_ohm[code];

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  const struct pbl_gh3x2x *gh = prv_dev(sensor);
  struct pbl_gh3x2x_state *state = gh->state;
  uint8_t slot = 0U;
  uint8_t rx = 0U;
  int c = prv_find(state, spec, &slot, &rx);
  uint32_t mult;
  int ret;

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (*val < 0) {
        return -EINVAL;
      }
      mult =
          (*val == 0) ? 0U : (uint32_t)(((uint64_t)state->base_rate_hz * 1000U) / (uint32_t)*val);
      state->sr_mult = (*val == 0) ? 0U : (uint16_t)PBL_CLAMP(mult, 1U, GH3X2X_SR_MULT_MAX);
      ret = prv_apply(gh);
      *val = (state->sr_mult == 0U) ? 0 : (int32_t)((state->base_rate_hz * 1000U) / state->sr_mult);
      return ret;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      state->latency_us = (*val < 0) ? PBL_SENSOR_LATENCY_NONE : *val;
      ret = prv_apply(gh);
      if (state->sampling) {
        *val =
            (int32_t)(state->batch * ((state->sr_mult * PBL_USEC_PER_SEC) / state->base_rate_hz));
      }
      return ret;
    case PBL_SENSOR_ATTR_ENABLE:
      if (c < 0) {
        return c;
      }
      state->enabled = (*val != 0) ? (state->enabled | PBL_BIT(c)) : (state->enabled & ~PBL_BIT(c));
      *val = (*val != 0) ? 1 : 0;
      return prv_apply(gh);
    case PBL_SENSOR_ATTR_LED_CURRENT:
      if (c < 0 || state->setup->slots[slot].led == PBL_GH3X2X_NO_LED) {
        return -ENOTSUP;
      }
      return prv_set_led(gh, slot, val);
    case PBL_SENSOR_ATTR_TIA_RESISTANCE:
      if (c < 0) {
        return c;
      }
      return prv_set_gain(gh, slot, rx, val);
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  const struct pbl_gh3x2x_state *state = prv_dev(sensor)->state;
  uint8_t slot = 0U;
  uint8_t rx = 0U;
  int c = prv_find(state, spec, &slot, &rx);
  uint8_t led;

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = (state->sr_mult == 0U) ? 0 : (int32_t)((state->base_rate_hz * 1000U) / state->sr_mult);
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = state->latency_us;
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = prv_batch_max(state);
      return 0;
    case PBL_SENSOR_ATTR_ENABLE:
      if (c < 0) {
        return c;
      }
      *val = (state->enabled & PBL_BIT(c)) != 0U;
      return 0;
    case PBL_SENSOR_ATTR_LED_CURRENT:
      led = (c < 0) ? PBL_GH3X2X_NO_LED : state->setup->slots[slot].led;
      if (led == PBL_GH3X2X_NO_LED) {
        return -ENOTSUP;
      }
      *val = (int32_t)((state->drv_code[slot] * state->led_fs_ua[led] + GH3X2X_DRV_CODE_MAX - 1U) /
                       GH3X2X_DRV_CODE_MAX);
      return 0;
    case PBL_SENSOR_ATTR_TIA_RESISTANCE:
      if (c < 0) {
        return c;
      }
      *val = s_gains_ohm[state->gain_code[slot][rx]];
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  const struct pbl_gh3x2x_state *state = prv_dev(sensor)->state;
  static int32_t s_led[PBL_ARRAY_SIZE(s_led_avail)];
  uint8_t slot = 0U;
  uint8_t rx = 0U;
  int c = prv_find(state, spec, &slot, &rx);

  switch (attr) {
    case PBL_SENSOR_ATTR_LED_CURRENT:
      if (c < 0 || state->setup->slots[slot].led == PBL_GH3X2X_NO_LED) {
        return -ENOTSUP;
      }
      memcpy(s_led, s_led_avail, sizeof(s_led));
      s_led[2] = (int32_t)state->led_fs_ua[state->setup->slots[slot].led];
      *avail = (struct pbl_sensor_attr_avail){
        .kind = PBL_SENSOR_AVAIL_RANGE,
        .num = PBL_ARRAY_SIZE(s_led),
        .vals = s_led,
      };
      return 0;
    case PBL_SENSOR_ATTR_TIA_RESISTANCE:
      *avail = (struct pbl_sensor_attr_avail){
        .kind = PBL_SENSOR_AVAIL_LIST,
        .num = PBL_ARRAY_SIZE(s_gains_ohm),
        .vals = s_gains_ohm,
      };
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_read_frame(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                          struct pbl_sensor_frame *frame) {
  struct pbl_gh3x2x_state *state = prv_dev(sensor)->state;
  struct pbl_sensor_chan chans[PBL_GH3X2X_MAX_CHANS];
  uint8_t num = prv_put_chans(state, chans);
  uint8_t n = 0U;

  if (!state->sampling || !state->last_valid) {
    return -ENODATA;
  }

  for (uint8_t i = 0U; i < num && (n + 1U) * GH3X2X_SAMPLE_SIZE <= PBL_SENSOR_FRAME_MAX; i++) {
    if (chans[i].type != type) {
      continue;
    }

    state->read_chans[n] = chans[i];
    state->read_chans[n].offset = n * GH3X2X_SAMPLE_SIZE;
    pbl_put_le24((uint32_t)state->last[i], &frame->data[n * GH3X2X_SAMPLE_SIZE]);
    n++;
  }

  frame->chans = state->read_chans;
  frame->num_chans = n;
  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

static int prv_flush(const struct pbl_sensor *sensor) {
  const struct pbl_gh3x2x *gh = prv_dev(sensor);
  int ret;

  if (!gh->state->sampling) {
    return 0;
  }

  ret = prv_wakeup(gh);
  if (ret != 0) {
    return ret;
  }

  prv_drain(gh);

  return prv_finish(gh, 0);
}

static void prv_buf_ready(const struct pbl_sensor *sensor) {
  (void)prv_flush(sensor);
}

int pbl_gh3x2x_load_setup(const struct pbl_sensor *sensor, const struct pbl_gh3x2x_setup *setup) {
  const struct pbl_gh3x2x *gh = prv_dev(sensor);
  struct pbl_gh3x2x_state *state = gh->state;
  int ret;

  if (setup == nullptr) {
    setup = &s_default_setup;
  }

  if ((setup->num_slots == 0U) || (setup->num_slots > PBL_GH3X2X_MAX_SLOTS)) {
    return -EINVAL;
  }

  pbl_sensor_lock(sensor);

  if (state->sampling) {
    pbl_sensor_unlock(sensor);
    return -EBUSY;
  }

  state->setup = setup;

  ret = prv_reset(gh);
  if (ret == 0) {
    ret = prv_finish(gh, prv_init_awake(gh));
  }

  pbl_sensor_unlock(sensor);

  return ret;
}

const struct pbl_sensor_ops pbl_gh3x2x_ops = {
  .init = prv_init,
  .read = prv_read_frame,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .attr_get_avail = prv_attr_get_avail,
  .flush = prv_flush,
  .buf_ready = prv_buf_ready,
};

#include PBL_DT_INSTANCES(goodix_gh3026)
