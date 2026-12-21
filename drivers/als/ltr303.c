/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/als/driver.h>
#include <pbl/drivers/als/ltr303.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DECLARE(driver_als, CONFIG_DRIVER_ALS_LOG_LEVEL);

#define LTR303_REG_ALS_CONTR     0x80U
#define LTR303_REG_ALS_MEAS_RATE 0x85U
#define LTR303_REG_PART_ID       0x86U
#define LTR303_REG_ALS_DATA_CH1  0x88U
#define LTR303_REG_ALS_STATUS    0x8CU

#define LTR303_ALS_CONTR_GAIN_MASK PBL_GENMASK(4, 2)
#define LTR303_ALS_CONTR_ACTIVE    PBL_BIT(0)

// 100 ms of integration, repeated every 100 ms
#define LTR303_ALS_MEAS_RATE_100MS 0x01U

#define LTR303_PART_ID_MASK PBL_GENMASK(7, 4)
#define LTR303_PART_ID      0xAU

#define LTR303_ALS_STATUS_INVALID   PBL_BIT(7)
#define LTR303_ALS_STATUS_GAIN_MASK PBL_GENMASK(6, 4)
#define LTR303_ALS_STATUS_NEW       PBL_BIT(2)

#define LTR303_STARTUP_MS 100U
#define LTR303_POLL_MS    10U
// A conversion in progress, another one, and the wake up
#define LTR303_TIMEOUT_MS 300U

// Counts past which a conversion may be saturated
#define LTR303_COUNTS_HIGH 60000U
// Counts at the lowest gain that the highest one takes, with a margin
#define LTR303_COUNTS_LOW 1000U

struct prv_gain {
  uint8_t times;
  uint8_t reg;
};

static const struct prv_gain s_gains[] = {{1U, 0U}, {48U, 6U}};

#define LTR303_GAIN_LOW  0U
#define LTR303_GAIN_HIGH 1U

// Levels are lux
const struct pbl_als_scale pbl_als_ltr303_scale = {.num = 1U, .den = 1U};

static const struct pbl_als_ltr303 *prv_get(const struct pbl_als *als) {
  return PBL_CONTAINER_OF(als, const struct pbl_als_ltr303, als);
}

static int prv_control(const struct pbl_als_ltr303 *dev, bool active) {
  return pbl_i2c_reg_write_byte(
      &dev->i2c, LTR303_REG_ALS_CONTR,
      PBL_FIELD_PREP(LTR303_ALS_CONTR_GAIN_MASK, s_gains[dev->state->gain].reg) |
          (active ? LTR303_ALS_CONTR_ACTIVE : 0U));
}

// The formula of the datasheet, for 100 ms of integration, in 1/10000 lux at a gain of 1
static uint32_t prv_lux(uint32_t ch0, uint32_t ch1, uint32_t gain) {
  const uint32_t ratio = (ch0 + ch1 == 0U) ? 0U : (ch1 * 100U) / (ch0 + ch1);
  int64_t lux = 0;

  if (ratio < 45U) {
    lux = 17743LL * ch0 + 11059LL * ch1;
  } else if (ratio < 64U) {
    lux = 42785LL * ch0 - 19548LL * ch1;
  } else if (ratio < 85U) {
    lux = 5926LL * ch0 + 1185LL * ch1;
  }

  lux /= 10000LL * gain;

  return (uint32_t)PBL_CLAMP(lux, 0, UINT16_MAX);
}

// True once a conversion at the gain in use is there, or when the read fails
static bool prv_ready(const struct pbl_als_ltr303 *dev, int *err) {
  uint8_t status;

  *err = pbl_i2c_reg_read_byte(&dev->i2c, LTR303_REG_ALS_STATUS, &status);
  if (*err != 0) {
    return true;
  }

  return (status & LTR303_ALS_STATUS_INVALID) == 0U && (status & LTR303_ALS_STATUS_NEW) != 0U &&
         PBL_FIELD_GET(LTR303_ALS_STATUS_GAIN_MASK, status) == s_gains[dev->state->gain].reg;
}

static int prv_read_data(const struct pbl_als_ltr303 *dev, uint32_t *ch0, uint32_t *ch1) {
  uint8_t data[4];
  int ret;

  ret = pbl_i2c_burst_read(&dev->i2c, LTR303_REG_ALS_DATA_CH1, data, sizeof(data));
  if (ret != 0) {
    return ret;
  }

  *ch1 = pbl_get_le16(&data[0]);
  *ch0 = pbl_get_le16(&data[2]);

  return 0;
}

// A conversion left unread by the last start would pass for a new one
static int prv_start(const struct pbl_als_ltr303 *dev) {
  uint32_t ch0;
  uint32_t ch1;
  int ret;

  ret = prv_read_data(dev, &ch0, &ch1);
  if (ret != 0) {
    return ret;
  }

  return prv_control(dev, true);
}

// Waits for a conversion, and for another at a lower gain if it saturates
static int prv_measure(const struct pbl_als_ltr303 *dev, uint32_t *level) {
  struct pbl_als_ltr303_state *state = dev->state;
  uint32_t ch0;
  uint32_t ch1;
  int err;
  int ret;

  for (;;) {
    ret = PBL_POLL_SLEEP_MS(prv_ready(dev, &err), LTR303_POLL_MS, LTR303_TIMEOUT_MS);
    if (ret != 0) {
      PBL_LOG_ERR("Data-ready timeout");
      return ret;
    }

    if (err != 0) {
      return err;
    }

    ret = prv_read_data(dev, &ch0, &ch1);
    if (ret != 0) {
      return ret;
    }

    if (state->gain == LTR303_GAIN_LOW || PBL_MAX(ch0, ch1) < LTR303_COUNTS_HIGH) {
      break;
    }

    state->gain = LTR303_GAIN_LOW;
    ret = prv_control(dev, true);
    if (ret != 0) {
      return ret;
    }
  }

  *level = prv_lux(ch0, ch1, s_gains[state->gain].times);
  state->cached_level = *level;
  state->cache_valid = true;

  // The next conversion is finer
  if (state->gain == LTR303_GAIN_LOW && PBL_MAX(ch0, ch1) < LTR303_COUNTS_LOW) {
    state->gain = LTR303_GAIN_HIGH;
    if (state->sampling) {
      return prv_control(dev, true);
    }
  }

  return 0;
}

static int prv_probe(const struct pbl_als_ltr303 *dev) {
  uint8_t id;
  int ret;

  pbl_sleep_ms(LTR303_STARTUP_MS);

  ret = pbl_i2c_reg_read_byte(&dev->i2c, LTR303_REG_PART_ID, &id);
  if (ret != 0) {
    return -ENODEV;
  }

  if (PBL_FIELD_GET(LTR303_PART_ID_MASK, id) != LTR303_PART_ID) {
    PBL_LOG_ERR("Unexpected part ID: 0x%02x", id);
    return -ENODEV;
  }

  ret = pbl_i2c_reg_write_byte(&dev->i2c, LTR303_REG_ALS_MEAS_RATE, LTR303_ALS_MEAS_RATE_100MS);
  if (ret != 0) {
    return ret;
  }

  return prv_control(dev, false);
}

static int prv_init(const struct pbl_als *als) {
  const struct pbl_als_ltr303 *dev = prv_get(als);
  int ret;

  dev->state->gain = LTR303_GAIN_HIGH;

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

static int prv_read_oneshot(const struct pbl_als_ltr303 *dev, uint32_t *level) {
  int err;
  int ret;

  ret = prv_start(dev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_measure(dev, level);
  err = prv_control(dev, false);

  return (ret != 0) ? ret : err;
}

static int prv_read(const struct pbl_als *als, uint32_t *level) {
  const struct pbl_als_ltr303 *dev = prv_get(als);
  const struct pbl_als_ltr303_state *state = dev->state;
  int err;

  if (!state->active) {
    return prv_read_oneshot(dev, level);
  }

  // Between conversions, or suspended, the last one stands
  if (state->cache_valid && (!state->sampling || !prv_ready(dev, &err))) {
    *level = state->cached_level;
    return 0;
  }

  if (!state->sampling) {
    return -ENODATA;
  }

  return prv_measure(dev, level);
}

static int prv_set_state(const struct pbl_als *als, bool active, bool sampling) {
  const struct pbl_als_ltr303 *dev = prv_get(als);
  struct pbl_als_ltr303_state *state = dev->state;
  int ret;

  if (sampling != state->sampling) {
    ret = sampling ? prv_start(dev) : prv_control(dev, false);
    if (ret != 0) {
      return ret;
    }

    state->sampling = sampling;
  }

  // A window does not reuse a level from before it
  if (active != state->active) {
    state->cache_valid = false;
    state->active = active;
  }

  return 0;
}

const struct pbl_als_ops pbl_als_ltr303_ops = {
  .init = prv_init,
  .read = prv_read,
  .set_state = prv_set_state,
};

#include PBL_DT_INSTANCES(liteon_ltr303)
