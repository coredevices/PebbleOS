/* SPDX-FileCopyrightText: 2025 Core Devices */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/light/w1160.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_light_w1160, CONFIG_DRIVER_SENSOR_LIGHT_LOG_LEVEL);

// Registers
#define W1160_STATE_REG            0x00
#define W1160_IT_FAST1_REG         0x02
#define W1160_IT_FAST2_REG         0x03
#define W1160_SAMPLE_FAST1_REG     0x05
#define W1160_SAMPLE_FAST2_REG     0x06
#define W1160_SAMPLE_SLOW1_REG     0x07
#define W1160_SAMPLE_SLOW2_REG     0x08
#define W1160_FLAG1_REG            0x10
#define W1160_DATA1_ALS_REG        0x13
#define W1160_DATA2_ALS_REG        0x14
#define W1160_DATA_GC_REG          0x17
#define W1160_POWER_MODE_REG       0x3D
#define W1160_PDT_ID_REG           0x3E
#define W1160_FIFOCTRL1_REG        0x60
#define W1160_FIFOCTRL1_REG_VALUE  0x20
#define W1160_FIFO1_WM_LV_REG      0x61
#define W1160_FIFO2_WM_LV_REG      0x62
#define W1160_FIFOCTRL2_REG        0x63
#define W1160_FIFO_FCNT1_REG       0x64
#define W1160_FIFO_FCNT2_REG       0x65
#define W1160_FIFO_OUT_REG         0x66
#define W1160_FIFO_FLAG_REG        0x67
#define W1160_FIFOCTRL3_REG        0x68
#define W1160_FIFOCTRL4_REG        0x69
#define W1160_AGCCTRL1_REG         0x6A
#define W1160_MANUAL_GAIN_CTRL_REG 0x6B
#define W1160_AGCCTRL2_REG         0x6C
#define W1160_THD_SAT_GC_REG       0x6D
#define W1160_IT_SLOW1_REG         0x6E
#define W1160_IT_SLOW2_REG         0x6F
#define W1160_SOFT_RESET_REG       0x80
// Configuration register bits
#define W1160_ALSCTRL_REG 0xA4

#define W1160_POR_WAIT_TIME           (40) /* ms, 35 ms and a margin */
#define W1160_AGCCTRL1_AGC_EN         PBL_BIT(7)
#define W1160_MANUAL_GAIN_CTRL_MGC_EN PBL_BIT(0)
#define W1160_AGCCTRL2_SEL_MODE       PBL_BIT(2) /* must be 1 */
#define W1160_AGCCTRL2_12B_MODE       PBL_BIT(3)
#define W1160_ALSCTRL_SAT_EN          PBL_BIT(1)
#define W1160_ALSCTRL_DATA_FORMAT12   PBL_BIT(2) /* 1:12bit 0:16bit */
#define W1160_DATA_GC_LVL_MASK        PBL_GENMASK(7, 4)
#define W1160_SAT_GC_CONFIG           (0x0A)
#define W1160_SLOW_IT_CONFIG1         (0x03) /* 99ms ((0x3E7+1) * 99us) */
#define W1160_SLOW_IT_CONFIG2         (0xE7)
#define W1160_SLOW_ST_CONFIG1         (0x07) /* 200ms ((0x7CF+1) * 100us) */
#define W1160_SLOW_ST_CONFIG2         (0xCF)
#define W1160_STATE_SAMPLING_EN       PBL_BIT(1)
#define W1160_CHIP_ID                 (0xE5)
#define W1160_FLG_ALS_DR              PBL_BIT(7)

#define W1160_RESULT_EXPONENT_SHIFT (12)
#define W1160_RESULT_MANTISSA_MASK  (0x0FFF)

#define W1160_ALS_POLL_DELAY_MS   (5)   /* ms between data-ready polls */
#define W1160_ALS_POLL_TIMEOUT_MS (200) /* max wait for ALS data-ready */

#define W1160_SETTLE_AFTER_ENABLE_MS (W1160_ALS_POLL_TIMEOUT_MS)

// Continuous conversions, one per W1160_SLOW_ST_CONFIG period of 200 ms
#define W1160_SAMPLING_MHZ 5000

struct w1160_reg_val {
  uint8_t reg;
  uint8_t val;
};

static const struct w1160_reg_val s_config[] = {
  {W1160_AGCCTRL1_REG, PBL_FIELD_PREP(W1160_AGCCTRL1_AGC_EN, 0)},
  {W1160_MANUAL_GAIN_CTRL_REG, PBL_FIELD_PREP(W1160_MANUAL_GAIN_CTRL_MGC_EN, 1)},
  {W1160_DATA_GC_REG, PBL_FIELD_PREP(W1160_DATA_GC_LVL_MASK, 15)},
  {W1160_AGCCTRL2_REG,
   PBL_FIELD_PREP(W1160_AGCCTRL2_SEL_MODE, 1) | PBL_FIELD_PREP(W1160_AGCCTRL2_12B_MODE, 0)},
  {W1160_ALSCTRL_REG,
   PBL_FIELD_PREP(W1160_ALSCTRL_SAT_EN, 0) | PBL_FIELD_PREP(W1160_ALSCTRL_DATA_FORMAT12, 0)},
  {W1160_THD_SAT_GC_REG, W1160_SAT_GC_CONFIG},
  {W1160_IT_SLOW1_REG, W1160_SLOW_IT_CONFIG1},
  {W1160_IT_SLOW2_REG, W1160_SLOW_IT_CONFIG2},
  {W1160_SAMPLE_SLOW1_REG, W1160_SLOW_ST_CONFIG1},
  {W1160_SAMPLE_SLOW2_REG, W1160_SLOW_ST_CONFIG2},
};

static const int32_t s_sampling_mhz[] = {W1160_SAMPLING_MHZ};

static const struct pbl_w1160 *prv_get(const struct pbl_sensor *sensor) {
  return PBL_CONTAINER_OF(sensor, const struct pbl_w1160, sensor);
}

static int prv_read_register(const struct pbl_w1160 *dev, uint8_t reg, uint8_t *val) {
  int ret;

  ret = pbl_i2c_reg_read_byte(&dev->i2c, reg, val);
  if (ret != 0) {
    PBL_LOG_ERR("Could not read register 0x%02x (%d)", reg, ret);
  }

  return ret;
}

static int prv_write_register(const struct pbl_w1160 *dev, uint8_t reg, uint8_t val) {
  int ret;

  ret = pbl_i2c_reg_write_byte(&dev->i2c, reg, val);
  if (ret != 0) {
    PBL_LOG_ERR("Could not write register 0x%02x (%d)", reg, ret);
  }

  return ret;
}

static int prv_read_data(const struct pbl_w1160 *dev, uint16_t *level) {
  uint8_t hi;
  uint8_t lo;
  int ret;

  ret = prv_read_register(dev, W1160_DATA1_ALS_REG, &hi);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_register(dev, W1160_DATA2_ALS_REG, &lo);
  if (ret != 0) {
    return ret;
  }

  *level = (uint16_t)((hi << 8) | lo);

  return 0;
}

// True once DATA_ALS is ready, or when the flag read fails
static bool prv_data_ready(const struct pbl_w1160 *dev, int *ret) {
  uint8_t flag;

  *ret = prv_read_register(dev, W1160_FLAG1_REG, &flag);

  return (*ret != 0) || ((flag & W1160_FLG_ALS_DR) != 0U);
}

// Wait for FLG_ALS_DR, then read DATA_ALS. Sampling must be enabled.
static int prv_read_data_polled(const struct pbl_w1160 *dev, uint16_t *level) {
  int read_ret;
  int ret;

  ret = PBL_POLL_SLEEP_MS(prv_data_ready(dev, &read_ret), W1160_ALS_POLL_DELAY_MS,
                          W1160_ALS_POLL_TIMEOUT_MS);
  if (read_ret != 0) {
    return read_ret;
  }

  if (ret != 0) {
    PBL_LOG_ERR("Data-ready timeout");
    return ret;
  }

  return prv_read_data(dev, level);
}

// Sampling has been on long enough for DATA_ALS to hold a real sample
static bool prv_sampling_has_settled(const struct pbl_w1160 *dev) {
  const uint64_t elapsed = pbl_uptime_ticks() - dev->state->sampling_started_ticks;

  return elapsed >= ((uint64_t)W1160_SETTLE_AFTER_ENABLE_MS * PBL_TICK_HZ / 1000U);
}

static int prv_read_oneshot(const struct pbl_w1160 *dev, uint16_t *level) {
  int ret;
  int ret_dis;

  ret = prv_write_register(dev, W1160_STATE_REG, W1160_STATE_SAMPLING_EN);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_data_polled(dev, level);

  ret_dis = prv_write_register(dev, W1160_STATE_REG, 0);
  if (ret != 0) {
    return ret;
  }

  return ret_dis;
}

static int prv_probe(const struct pbl_w1160 *dev) {
  uint8_t chip_id;
  int ret;

  pbl_sleep_ms(W1160_POR_WAIT_TIME);

  ret = prv_read_register(dev, W1160_PDT_ID_REG, &chip_id);
  if (ret != 0) {
    return -ENODEV;
  }

  if (chip_id != W1160_CHIP_ID) {
    PBL_LOG_ERR("Unexpected chip ID: 0x%02x", chip_id);
    return -ENODEV;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_config); i++) {
    ret = prv_write_register(dev, s_config[i].reg, s_config[i].val);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_init(const struct pbl_sensor *sensor) {
  const struct pbl_w1160 *dev = prv_get(sensor);
  int ret;

  ret = pbl_regulator_enable(dev->supply);
  if (ret != 0) {
    return ret;
  }

  ret = prv_probe(dev);
  if (ret != 0) {
    (void)pbl_regulator_disable(dev->supply);
  }

  return ret;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  const struct pbl_w1160 *dev = prv_get(sensor);
  uint16_t level;
  int ret;

  if (!dev->state->sampling) {
    ret = prv_read_oneshot(dev, &level);
  } else if (prv_sampling_has_settled(dev)) {
    ret = prv_read_data(dev, &level);
  } else {
    ret = prv_read_data_polled(dev, &level);
  }

  if (ret != 0) {
    return ret;
  }

  pbl_put_le16(level, frame->data);
  frame->chans = sensor->chans;
  frame->num_chans = sensor->num_chans;
  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

static int prv_set_sampling(const struct pbl_w1160 *dev, bool sampling) {
  struct pbl_w1160_state *state = dev->state;
  int ret;

  if (sampling == state->sampling) {
    return 0;
  }

  ret = prv_write_register(dev, W1160_STATE_REG, PBL_FIELD_PREP(W1160_STATE_SAMPLING_EN, sampling));
  if (ret != 0) {
    return ret;
  }

  state->sampling = sampling;
  if (sampling) {
    state->sampling_started_ticks = pbl_uptime_ticks();
  }

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  int ret;

  if (attr != PBL_SENSOR_ATTR_SAMPLING_FREQUENCY) {
    return -ENOTSUP;
  }

  ret = prv_set_sampling(prv_get(sensor), *val > 0);
  if (ret != 0) {
    return ret;
  }

  *val = (*val > 0) ? W1160_SAMPLING_MHZ : 0;

  return 0;
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  const struct pbl_sensor_chan *chan = &sensor->chans[0];

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = prv_get(sensor)->state->sampling ? W1160_SAMPLING_MHZ : 0;
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
      *val = (int32_t)PBL_MIN(
          (uint64_t)UINT16_MAX * 1000U * (uint32_t)chan->scale_num / (uint32_t)chan->scale_den,
          (uint64_t)INT32_MAX);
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
    .num = PBL_ARRAY_SIZE(s_sampling_mhz),
    .vals = s_sampling_mhz,
  };

  return 0;
}

const struct pbl_sensor_ops pbl_w1160_ops = {
  .init = prv_init,
  .read = prv_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .attr_get_avail = prv_attr_get_avail,
};

#include PBL_DT_INSTANCES(sensortek_w1160)
