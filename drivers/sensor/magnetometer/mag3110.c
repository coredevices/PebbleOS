/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/magnetometer/mag3110.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_mag_mag3110, CONFIG_DRIVER_SENSOR_MAG_LOG_LEVEL);

#define MAG3110_REG_DR_STATUS 0x00U
#define MAG3110_REG_OUT_X_MSB 0x01U
#define MAG3110_REG_WHO_AM_I  0x07U
#define MAG3110_REG_SYSMOD    0x08U
#define MAG3110_REG_CTRL_REG1 0x10U
#define MAG3110_REG_CTRL_REG2 0x11U

#define MAG3110_WHO_AM_I_VALUE 0xC4U

#define MAG3110_DR_STATUS_ZYXDR PBL_BIT(3)

#define MAG3110_CTRL_REG1_DR_MASK PBL_GENMASK(7, 5)
#define MAG3110_CTRL_REG1_TM      PBL_BIT(1)
#define MAG3110_CTRL_REG1_AC      PBL_BIT(0)

#define MAG3110_CTRL_REG2_AUTO_MRST_EN PBL_BIT(7)
#define MAG3110_CTRL_REG2_RAW          PBL_BIT(5)

#define MAG3110_SYSMOD_STANDBY 0x00U

// A single measurement at 16 times oversampling, with margin
#define MAG3110_MEAS_TIMEOUT_MS 20U

// Leaving active mode takes up to a sample interval, the longest 1.6 s
#define MAG3110_STANDBY_TIMEOUT_MS 1700U

// Signed, 10 counts per uT: 100 nT per count
const struct pbl_sensor_chan pbl_mag3110_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_MAGN, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_BE, 100, 1, -9, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_MAGN, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_BE, 100, 1, -9, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_MAGN, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_BE, 100, 1, -9, 0),
};

// Output data rates at 16 times oversampling, ascending; DR is 7 minus the index
static const int32_t s_rates_mhz[] = {625, 1250, 2500, 5000, 10000, 20000, 40000, 80000};

static const struct pbl_mag3110 *s_dev;

static int prv_read(uint8_t reg, uint8_t *data, uint32_t len) {
  int ret;

  ret = pbl_i2c_burst_read(&s_dev->i2c, reg, data, len);
  if (ret != 0) {
    PBL_LOG_ERR("Could not read register 0x%02x (%d)", reg, ret);
  }

  return ret;
}

static int prv_write(uint8_t reg, uint8_t val) {
  int ret;

  ret = pbl_i2c_reg_write_byte(&s_dev->i2c, reg, val);
  if (ret != 0) {
    PBL_LOG_ERR("Could not write register 0x%02x (%d)", reg, ret);
  }

  return ret;
}

static bool prv_has_irq(void) {
  return pbl_irq_spec_is_connected(&s_dev->irq);
}

static int prv_standby(void) {
  uint8_t sysmod = 0xFFU;
  int err = 0;
  int ret;

  ret = prv_write(MAG3110_REG_CTRL_REG1, 0x00U);
  if (ret != 0) {
    return ret;
  }

  ret = PBL_POLL_SLEEP_MS(
      (err = prv_read(MAG3110_REG_SYSMOD, &sysmod, 1)) != 0 || sysmod == MAG3110_SYSMOD_STANDBY, 2,
      MAG3110_STANDBY_TIMEOUT_MS);
  if (ret != 0) {
    PBL_LOG_ERR("Could not enter standby (%d)", ret);
    return ret;
  }

  return err;
}

static int prv_is_data_ready(bool *ready) {
  uint8_t status;
  int ret;

  ret = prv_read(MAG3110_REG_DR_STATUS, &status, 1);
  if (ret != 0) {
    return ret;
  }

  *ready = (status & MAG3110_DR_STATUS_ZYXDR) != 0U;

  return 0;
}

static int prv_read_sample(uint8_t *frame) {
  return prv_read(MAG3110_REG_OUT_X_MSB, frame, MAG3110_FRAME_SIZE);
}

static int prv_set_rate_hw(uint8_t rate) {
  int ret;

  ret = prv_standby();
  if (ret != 0) {
    return ret;
  }

  // Clear a sample left over, which keeps the interrupt line high
  ret = prv_read_sample(s_dev->state->discard);
  if (ret != 0) {
    return ret;
  }

  if (rate == 0U) {
    return 0;
  }

  return prv_write(MAG3110_REG_CTRL_REG1,
                   PBL_FIELD_PREP(MAG3110_CTRL_REG1_DR_MASK, PBL_ARRAY_SIZE(s_rates_mhz) - rate) |
                       MAG3110_CTRL_REG1_AC);
}

static void prv_irq_handler(void *arg) {
  s_dev->state->irq_time_us = pbl_uptime_us();
  pbl_work_submit(&pbl_sys_workq_high, &s_dev->state->work);
}

static void prv_work_fn(struct pbl_work *work) {
  struct pbl_mag3110_state *state = s_dev->state;
  uint8_t *frame;
  int ret;

  pbl_sensor_lock(&s_dev->sensor);

  if (state->rate == 0U) {
    goto out;
  }

  frame = state->report ? pbl_sensor_buf_alloc(&s_dev->sensor, nullptr) : nullptr;
  if (frame == nullptr) {
    // Clear the sample all the same, for the line to rise again
    ret = prv_read_sample(state->discard);
    goto recheck;
  }

  ret = prv_read_sample(frame);
  if (ret != 0) {
    pbl_sensor_buf_free(&s_dev->sensor, frame);
    goto recheck;
  }

  const struct pbl_sensor_batch batch = {
    .data = frame,
    .chans = pbl_mag3110_chans,
    .num_chans = PBL_ARRAY_SIZE(pbl_mag3110_chans),
    .stride = MAG3110_FRAME_SIZE,
    .num_frames = 1U,
    .timestamp_us = state->irq_time_us,
    .interval_us = pbl_sensor_mhz_to_us(s_rates_mhz[state->rate - 1U]),
  };

  pbl_sensor_report(&s_dev->sensor, &batch);

recheck:
  // A sample left unread keeps the line high, with no edge to come: read it again now, or after a
  // sample interval when the read failed
  if (pbl_gpio_get(&s_dev->irq_in) > 0) {
    if (ret == 0) {
      pbl_work_submit(&pbl_sys_workq_high, &state->work);
    } else {
      pbl_delayed_work_reschedule(
          &pbl_sys_workq_high, &state->recheck,
          PBL_TICKS(pbl_ms_to_ticks(
              PBL_DIV_ROUND_UP(pbl_sensor_mhz_to_us(s_rates_mhz[state->rate - 1U]), 1000U))));
    }
  }

out:
  pbl_sensor_unlock(&s_dev->sensor);
}

static int prv_init(const struct pbl_sensor *sensor) {
  uint8_t whoami;
  int ret;

  s_dev = PBL_CONTAINER_OF(sensor, const struct pbl_mag3110, sensor);
  pbl_work_init(&s_dev->state->work, prv_work_fn);
  pbl_delayed_work_init(&s_dev->state->recheck, prv_work_fn);

  ret = prv_read(MAG3110_REG_WHO_AM_I, &whoami, 1);
  if (ret != 0) {
    return -ENODEV;
  }

  if (whoami != MAG3110_WHO_AM_I_VALUE) {
    PBL_LOG_ERR("Unexpected id: 0x%02x!=0x%02x", whoami, MAG3110_WHO_AM_I_VALUE);
    return -ENODEV;
  }

  ret = prv_set_rate_hw(0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(MAG3110_REG_CTRL_REG2, MAG3110_CTRL_REG2_AUTO_MRST_EN | MAG3110_CTRL_REG2_RAW);
  if (ret != 0) {
    return ret;
  }

  if (!prv_has_irq()) {
    return 0;
  }

  ret = pbl_gpio_configure(&s_dev->irq_in, PBL_GPIO_INPUT);
  if (ret != 0) {
    PBL_LOG_ERR("Could not configure the interrupt input (%d)", ret);
    return ret;
  }

  ret = pbl_intc_request(&s_dev->irq, prv_irq_handler, nullptr);
  if (ret != 0) {
    PBL_LOG_ERR("Could not request the interrupt (%d)", ret);
    return ret;
  }

  ret = pbl_intc_enable(&s_dev->irq);
  if (ret != 0) {
    PBL_LOG_ERR("Could not enable the interrupt (%d)", ret);
    return ret;
  }

  return 0;
}

static int prv_set_rate(int32_t *mhz) {
  struct pbl_mag3110_state *state = s_dev->state;
  uint8_t rate = 0U;
  int ret;

  if (*mhz < 0) {
    return -EINVAL;
  }

  if (*mhz > 0) {
    rate = 1U;
    while (rate < PBL_ARRAY_SIZE(s_rates_mhz) && s_rates_mhz[rate - 1U] < *mhz) {
      rate++;
    }
  }

  if (rate != state->rate) {
    PBL_LOG_DBG("Setting sample rate to %" PRId32 " mHz",
                (rate == 0U) ? 0 : s_rates_mhz[rate - 1U]);

    ret = prv_set_rate_hw(rate);
    if (ret != 0) {
      return ret;
    }

    state->rate = rate;
  }

  *mhz = (rate == 0U) ? 0 : s_rates_mhz[rate - 1U];

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      return prv_set_rate(val);
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      if (!prv_has_irq()) {
        return -ENOTSUP;
      }
      // No FIFO: every frame, or none
      s_dev->state->report = *val >= 0;
      *val = s_dev->state->report ? 0 : PBL_SENSOR_LATENCY_NONE;
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = (s_dev->state->rate == 0U) ? 0 : s_rates_mhz[s_dev->state->rate - 1U];
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = s_dev->state->report ? 0 : PBL_SENSOR_LATENCY_NONE;
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = 1;
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  if (attr != PBL_SENSOR_ATTR_SAMPLING_FREQUENCY) {
    return -ENOTSUP;
  }

  *avail = (struct pbl_sensor_attr_avail){
    .kind = PBL_SENSOR_AVAIL_LIST,
    .num = PBL_ARRAY_SIZE(s_rates_mhz),
    .vals = s_rates_mhz,
  };

  return 0;
}

static int prv_measure(void) {
  bool ready = false;
  int err = 0;
  int ret;

  ret = prv_write(MAG3110_REG_CTRL_REG1, MAG3110_CTRL_REG1_TM);
  if (ret != 0) {
    return ret;
  }

  ret = PBL_POLL_SLEEP_MS((err = prv_is_data_ready(&ready)) != 0 || ready, 1,
                          MAG3110_MEAS_TIMEOUT_MS);
  if (ret != 0) {
    return ret;
  }

  return err;
}

static int prv_sensor_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                           struct pbl_sensor_frame *frame) {
  int ret;

  if (s_dev->state->rate == 0U) {
    ret = prv_measure();
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_read_sample(frame->data);
  if (ret != 0) {
    return ret;
  }

  frame->chans = pbl_mag3110_chans;
  frame->num_chans = PBL_ARRAY_SIZE(pbl_mag3110_chans);
  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

const struct pbl_sensor_ops pbl_mag3110_ops = {
  .init = prv_init,
  .read = prv_sensor_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .attr_get_avail = prv_attr_get_avail,
};

#include PBL_DT_INSTANCES(fsl_mag3110)
