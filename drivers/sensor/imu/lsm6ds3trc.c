/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/imu/lsm6ds3trc.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_imu_lsm6ds3trc, CONFIG_DRIVER_SENSOR_IMU_LOG_LEVEL);

#define LSM6DS3TRC_REG_FIFO_CTRL1    0x06U
#define LSM6DS3TRC_REG_FIFO_CTRL3    0x08U
#define LSM6DS3TRC_REG_FIFO_CTRL5    0x0AU
#define LSM6DS3TRC_REG_INT1_CTRL     0x0DU
#define LSM6DS3TRC_REG_WHO_AM_I      0x0FU
#define LSM6DS3TRC_REG_CTRL1_XL      0x10U
#define LSM6DS3TRC_REG_CTRL2_G       0x11U
#define LSM6DS3TRC_REG_CTRL3_C       0x12U
#define LSM6DS3TRC_REG_CTRL6_C       0x15U
#define LSM6DS3TRC_REG_CTRL7_G       0x16U
#define LSM6DS3TRC_REG_WAKE_UP_SRC   0x1BU
#define LSM6DS3TRC_REG_STATUS        0x1EU
#define LSM6DS3TRC_REG_OUT_TEMP      0x20U
#define LSM6DS3TRC_REG_OUT_G         0x22U
#define LSM6DS3TRC_REG_OUT_XL        0x28U
#define LSM6DS3TRC_REG_FIFO_STATUS1  0x3AU
#define LSM6DS3TRC_REG_FIFO_DATA_OUT 0x3EU
#define LSM6DS3TRC_REG_TAP_CFG       0x58U
#define LSM6DS3TRC_REG_WAKE_UP_THS   0x5BU
#define LSM6DS3TRC_REG_MD1_CFG       0x5EU

#define LSM6DS3TRC_WHO_AM_I 0x6AU

#define LSM6DS3TRC_FIFO_CTRL3_DEC_G_MASK  PBL_GENMASK(5, 3)
#define LSM6DS3TRC_FIFO_CTRL3_DEC_XL_MASK PBL_GENMASK(2, 0)
#define LSM6DS3TRC_FIFO_DEC_NONE          1U

#define LSM6DS3TRC_FIFO_CTRL5_ODR_MASK  PBL_GENMASK(6, 3)
#define LSM6DS3TRC_FIFO_CTRL5_MODE_MASK PBL_GENMASK(2, 0)
#define LSM6DS3TRC_FIFO_MODE_BYPASS     0U
#define LSM6DS3TRC_FIFO_MODE_CONTINUOUS 6U

#define LSM6DS3TRC_INT1_CTRL_FTH PBL_BIT(3)

// The range and rate of both sensors have the same layout
#define LSM6DS3TRC_CTRL_ODR_MASK PBL_GENMASK(7, 4)
#define LSM6DS3TRC_CTRL_FS_MASK  PBL_GENMASK(3, 2)
#define LSM6DS3TRC_CTRL2_G_FS125 PBL_BIT(1)

#define LSM6DS3TRC_CTRL3_C_BDU      PBL_BIT(6)
#define LSM6DS3TRC_CTRL3_C_IF_INC   PBL_BIT(2)
#define LSM6DS3TRC_CTRL3_C_SW_RESET PBL_BIT(0)

// High-performance mode off, for low-power and normal modes up to 208 Hz
#define LSM6DS3TRC_CTRL6_C_XL_HM_OFF PBL_BIT(4)
#define LSM6DS3TRC_CTRL7_G_HM_OFF    PBL_BIT(7)

#define LSM6DS3TRC_WAKE_UP_SRC_WU PBL_BIT(3)
#define LSM6DS3TRC_WAKE_UP_SRC_X  PBL_BIT(2)
#define LSM6DS3TRC_WAKE_UP_SRC_Y  PBL_BIT(1)

#define LSM6DS3TRC_STATUS_TDA  PBL_BIT(2)
#define LSM6DS3TRC_STATUS_GDA  PBL_BIT(1)
#define LSM6DS3TRC_STATUS_XLDA PBL_BIT(0)

// FIFO status: words queued, and place in a frame of the next one
#define LSM6DS3TRC_FIFO_STATUS_DIFF_MASK    PBL_GENMASK(10, 0)
#define LSM6DS3TRC_FIFO_STATUS_PATTERN_MASK PBL_GENMASK(9, 0)

#define LSM6DS3TRC_TAP_CFG_INT_EN PBL_BIT(7)

#define LSM6DS3TRC_WK_THS_MAX  63
#define LSM6DS3TRC_WK_THS_STEP 64

#define LSM6DS3TRC_MD1_CFG_INT1_WU PBL_BIT(5)

#define LSM6DS3TRC_BOOT_MS          20U
#define LSM6DS3TRC_RESET_TIMEOUT_MS 10U
#define LSM6DS3TRC_DRDY_TIMEOUT_MS  300U
// The gyroscope reports data as ready before it has started, but not the angular velocity
#define LSM6DS3TRC_GYR_STARTUP_MS 100U
// Samples the accelerometer takes to settle when it starts with the gyroscope running
#define LSM6DS3TRC_ACC_STARTUP 4U

#define LSM6DS3TRC_WORD_SIZE 2U

static const int32_t s_freqs_mhz[] = {12500,  26000,  52000,   104000,  208000,
                                      416000, 833000, 1660000, 3330000, 6660000};

#define LSM6DS3TRC_RATE_MAX PBL_ARRAY_SIZE(s_freqs_mhz)
// Accelerometer rate kept for shake detection alone, 26 Hz
#define LSM6DS3TRC_SHAKE_RATE 2U
// Rate of single measurements, 104 Hz
#define LSM6DS3TRC_READ_RATE 4U
// Fastest rate out of high-performance mode, 208 Hz
#define LSM6DS3TRC_LP_RATE_MAX 5U

// Counts to um/s2 at a range in mg, 1 mg being 9806.65 um/s2 = 196133 / 20
#define LSM6DS3TRC_UMS2_NUM(mg) (((mg) / 10) * 196133)
#define LSM6DS3TRC_UMS2_DEN     (2 * 32768)

#define LSM6DS3TRC_MG_TO_MM_S2(mg) ((int32_t)(((mg) * 196133LL + 10000) / 20000))

#define LSM6DS3TRC_ACC_CHAN(mod, offset, mg)                                                     \
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, mod, offset, PBL_SENSOR_FMT_S16_LE, LSM6DS3TRC_UMS2_NUM(mg), \
                  LSM6DS3TRC_UMS2_DEN, -6, 0)

#define LSM6DS3TRC_ACC_CHANS(offset, mg)                       \
  LSM6DS3TRC_ACC_CHAN(PBL_SENSOR_MOD_X, (offset), mg),         \
      LSM6DS3TRC_ACC_CHAN(PBL_SENSOR_MOD_Y, (offset) + 2, mg), \
      LSM6DS3TRC_ACC_CHAN(PBL_SENSOR_MOD_Z, (offset) + 4, mg)

// A count is 35 udps per dps of range, 1 udps being pi/180 urad/s ~ 17453/1000000 urad/s
#define LSM6DS3TRC_GYR_CHAN(mod, offset)                                   \
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, mod, offset, PBL_SENSOR_FMT_S16_LE, \
                  CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS * 35 * 17453, 1000000, -6, 0)

#define LSM6DS3TRC_GYR_CHANS                                                          \
  LSM6DS3TRC_GYR_CHAN(PBL_SENSOR_MOD_X, 0), LSM6DS3TRC_GYR_CHAN(PBL_SENSOR_MOD_Y, 2), \
      LSM6DS3TRC_GYR_CHAN(PBL_SENSOR_MOD_Z, 4)

// 0 is 25 degC, 256 counts per K
#define LSM6DS3TRC_TEMP_CHAN                                                                     \
  PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 12, PBL_SENSOR_FMT_S16_LE, 1000000, 256, \
                  -6, 25000000)

#define LSM6DS3TRC_GYR_FS                                                            \
  ((CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 125)                              \
       ? LSM6DS3TRC_CTRL2_G_FS125                                                    \
       : PBL_FIELD_PREP(LSM6DS3TRC_CTRL_FS_MASK,                                     \
                        (CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 250)    ? 0U \
                        : (CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 500)  ? 1U \
                        : (CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 1000) ? 2U \
                                                                                : 3U))

static_assert(CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 125 ||
                  CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 250 ||
                  CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 500 ||
                  CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 1000 ||
                  CONFIG_SENSOR_IMU_LSM6DS3TRC_GYRO_SCALE_DPS == 2000,
              "gyroscope scale of 125, 250, 500, 1000 or 2000 dps");

// Ranges, ascending; 4 g by default
#define LSM6DS3TRC_RANGE_DEFAULT    1U
#define LSM6DS3TRC_RANGE_DEFAULT_MG 4000
static const uint16_t s_range_mg[] = {2000U, 4000U, 8000U, 16000U};
static const int32_t s_ranges_mm_s2[] = {
  LSM6DS3TRC_MG_TO_MM_S2(2000), LSM6DS3TRC_MG_TO_MM_S2(4000), LSM6DS3TRC_MG_TO_MM_S2(8000),
  LSM6DS3TRC_MG_TO_MM_S2(16000)
};
static const uint8_t s_range_fs[] = {0U, 2U, 3U, 1U};

#define LSM6DS3TRC_SHAKE_DEFAULT_MM_S2 LSM6DS3TRC_MG_TO_MM_S2(156)

// Angular velocity then acceleration: the data registers, and the FIFO frames of both
#define LSM6DS3TRC_IMU_CHANS(mg) {LSM6DS3TRC_GYR_CHANS, LSM6DS3TRC_ACC_CHANS(6, mg)}

static const struct pbl_sensor_chan s_imu_chans[][6] = {
  LSM6DS3TRC_IMU_CHANS(2000), LSM6DS3TRC_IMU_CHANS(4000), LSM6DS3TRC_IMU_CHANS(8000),
  LSM6DS3TRC_IMU_CHANS(16000)
};

// FIFO frames of the accelerometer alone
static const struct pbl_sensor_chan s_acc_chans[][3] = {
  {LSM6DS3TRC_ACC_CHANS(0, 2000)},
  {LSM6DS3TRC_ACC_CHANS(0, 4000)},
  {LSM6DS3TRC_ACC_CHANS(0, 8000)},
  {LSM6DS3TRC_ACC_CHANS(0, 16000)},
};

static const struct pbl_sensor_chan s_temp_chans[] = {LSM6DS3TRC_TEMP_CHAN};

const struct pbl_sensor_chan pbl_lsm6ds3trc_chans[] = {
  LSM6DS3TRC_GYR_CHANS, LSM6DS3TRC_ACC_CHANS(6, LSM6DS3TRC_RANGE_DEFAULT_MG), LSM6DS3TRC_TEMP_CHAN
};

// The single instance, for interrupt and work contexts
static const struct pbl_lsm6ds3trc *s_dev;

static int prv_read(uint8_t reg, void *data, uint32_t len) {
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

static uint32_t prv_rate_us(uint8_t rate) {
  return (rate == 0U) ? 0U : pbl_sensor_mhz_to_us(s_freqs_mhz[rate - 1U]);
}

static bool prv_has_irq(void) {
  return pbl_irq_spec_is_connected(&s_dev->int1);
}

static uint8_t prv_fifo_rate(void) {
  return PBL_MAX(s_dev->state->accel_rate, s_dev->state->gyro_rate);
}

static uint8_t prv_fifo_frame_size(void) {
  return ((s_dev->state->accel_req != 0U) ? LSM6DS3TRC_SENSOR_FRAME_SIZE : 0U) +
         ((s_dev->state->gyro_req != 0U) ? LSM6DS3TRC_SENSOR_FRAME_SIZE : 0U);
}

//! Most frames a batch buffer holds
static uint16_t prv_batch_max(void) {
  const uint8_t frame_size = prv_fifo_frame_size();

  return LSM6DS3TRC_BUF_SIZE / ((frame_size != 0U) ? frame_size : LSM6DS3TRC_SENSOR_FRAME_SIZE);
}

static void prv_batch_chans(const struct pbl_sensor_chan **chans, uint8_t *num) {
  const struct pbl_lsm6ds3trc_state *state = s_dev->state;

  if (state->accel_req != 0U && state->gyro_req != 0U) {
    *chans = s_imu_chans[state->range];
    *num = 6U;
  } else if (state->accel_req != 0U) {
    *chans = s_acc_chans[state->range];
    *num = 3U;
  } else {
    *chans = s_imu_chans[state->range];
    *num = 3U;
  }
}

static int prv_fifo_level(uint16_t *words, uint16_t *pattern) {
  uint8_t status[4];
  int ret;

  ret = prv_read(LSM6DS3TRC_REG_FIFO_STATUS1, status, sizeof(status));
  if (ret != 0) {
    return ret;
  }

  *words = PBL_FIELD_GET(LSM6DS3TRC_FIFO_STATUS_DIFF_MASK, pbl_get_le16(&status[0]));
  *pattern = PBL_FIELD_GET(LSM6DS3TRC_FIFO_STATUS_PATTERN_MASK, pbl_get_le16(&status[2]));

  return 0;
}

//! Report what the FIFO holds
static int prv_drain(void) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;
  const uint8_t frame_size = prv_fifo_frame_size();
  const uint16_t frame_words = frame_size / LSM6DS3TRC_WORD_SIZE;
  uint8_t skip[2U * LSM6DS3TRC_SENSOR_FRAME_SIZE];
  uint16_t words;
  uint16_t pattern;
  uint16_t frames;
  uint16_t size;
  uint8_t *buf;
  int ret;

  if (state->fifo_frames == 0U || frame_size == 0U) {
    return 0;
  }

  ret = prv_fifo_level(&words, &pattern);
  if (ret != 0) {
    return ret;
  }

  const uint64_t now_us = pbl_uptime_us();

  // Frames overwritten in part leave the read in the middle of one
  if (pattern != 0U && pattern < frame_words) {
    const uint16_t rest = frame_words - pattern;

    if (words < rest) {
      return 0;
    }

    ret = prv_read(LSM6DS3TRC_REG_FIFO_DATA_OUT, skip, rest * LSM6DS3TRC_WORD_SIZE);
    if (ret != 0) {
      return ret;
    }

    words -= rest;
  }

  frames = words / frame_words;
  if (frames == 0U) {
    return 0;
  }

  buf = pbl_sensor_buf_alloc(&s_dev->sensor, &size);
  if (buf == nullptr) {
    return -ENOMEM;
  }

  const uint16_t num = PBL_MIN(frames, size / frame_size);

  ret = prv_read(LSM6DS3TRC_REG_FIFO_DATA_OUT, buf, (uint32_t)num * frame_size);
  if (ret != 0) {
    pbl_sensor_buf_free(&s_dev->sensor, buf);
    return ret;
  }

  const uint32_t interval_us = prv_rate_us(prv_fifo_rate());
  struct pbl_sensor_batch batch = {
    .data = buf,
    .stride = frame_size,
    .num_frames = num,
    // The time of the last frame read, with others left when they did not fit
    .timestamp_us = now_us - (uint64_t)(frames - num) * interval_us,
    .interval_us = interval_us,
  };

  prv_batch_chans(&batch.chans, &batch.num_chans);

  pbl_sensor_report(&s_dev->sensor, &batch);

  return 0;
}

//! Set the rate and range of the accelerometer, 0 to power it down
static int prv_write_accel(uint8_t rate) {
  int ret;

  ret = prv_write(LSM6DS3TRC_REG_CTRL6_C,
                  (rate <= LSM6DS3TRC_LP_RATE_MAX) ? LSM6DS3TRC_CTRL6_C_XL_HM_OFF : 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(LSM6DS3TRC_REG_CTRL1_XL,
                  PBL_FIELD_PREP(LSM6DS3TRC_CTRL_ODR_MASK, rate) |
                      PBL_FIELD_PREP(LSM6DS3TRC_CTRL_FS_MASK, s_range_fs[s_dev->state->range]));
  if (ret != 0) {
    return ret;
  }

  if (rate != 0U && s_dev->state->accel_rate == 0U && s_dev->state->gyro_rate != 0U) {
    pbl_sleep_ms(PBL_DIV_ROUND_UP(LSM6DS3TRC_ACC_STARTUP * prv_rate_us(rate), 1000U));
  }

  return 0;
}

//! Set the rate of the gyroscope, 0 to power it down
static int prv_write_gyro(uint8_t rate) {
  int ret;

  ret = prv_write(LSM6DS3TRC_REG_CTRL7_G,
                  (rate <= LSM6DS3TRC_LP_RATE_MAX) ? LSM6DS3TRC_CTRL7_G_HM_OFF : 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(LSM6DS3TRC_REG_CTRL2_G,
                  PBL_FIELD_PREP(LSM6DS3TRC_CTRL_ODR_MASK, rate) | LSM6DS3TRC_GYR_FS);
  if (ret != 0) {
    return ret;
  }

  if (rate != 0U && s_dev->state->gyro_rate == 0U) {
    pbl_sleep_ms(LSM6DS3TRC_GYR_STARTUP_MS);
  }

  return 0;
}

static int prv_configure_fifo(void) {
  const struct pbl_lsm6ds3trc_state *state = s_dev->state;
  const uint16_t fth = state->fifo_frames * prv_fifo_frame_size() / LSM6DS3TRC_WORD_SIZE;
  uint8_t ctrl[2];
  int ret;

  if (state->fifo_frames == 0U) {
    return 0;
  }

  pbl_put_le16(fth, ctrl);
  ret = pbl_i2c_burst_write(&s_dev->i2c, LSM6DS3TRC_REG_FIFO_CTRL1, ctrl, sizeof(ctrl));
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(LSM6DS3TRC_REG_FIFO_CTRL3,
                  PBL_FIELD_PREP(LSM6DS3TRC_FIFO_CTRL3_DEC_G_MASK,
                                 (state->gyro_req != 0U) ? LSM6DS3TRC_FIFO_DEC_NONE : 0U) |
                      PBL_FIELD_PREP(LSM6DS3TRC_FIFO_CTRL3_DEC_XL_MASK,
                                     (state->accel_req != 0U) ? LSM6DS3TRC_FIFO_DEC_NONE : 0U));
  if (ret != 0) {
    return ret;
  }

  return prv_write(
      LSM6DS3TRC_REG_FIFO_CTRL5,
      PBL_FIELD_PREP(LSM6DS3TRC_FIFO_CTRL5_ODR_MASK, prv_fifo_rate()) |
          PBL_FIELD_PREP(LSM6DS3TRC_FIFO_CTRL5_MODE_MASK, LSM6DS3TRC_FIFO_MODE_CONTINUOUS));
}

//! Apply the requested rates, FIFO and interrupt sources
static int prv_apply(void) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;
  uint8_t accel = state->accel_req;
  uint8_t gyro = state->gyro_req;
  int ret;

  // Without tags, the types in the FIFO sample at one rate
  if (accel != 0U && gyro != 0U) {
    accel = PBL_MAX(accel, gyro);
    gyro = accel;
  }

  if (accel == 0U && state->shake) {
    accel = LSM6DS3TRC_SHAKE_RATE;
  }

  // Bypass empties the FIFO
  ret = prv_write(LSM6DS3TRC_REG_FIFO_CTRL5,
                  PBL_FIELD_PREP(LSM6DS3TRC_FIFO_CTRL5_MODE_MASK, LSM6DS3TRC_FIFO_MODE_BYPASS));
  if (ret != 0) {
    return ret;
  }

  state->fifo_frames = 0U;

  ret = prv_write_accel(accel);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_gyro(gyro);
  if (ret != 0) {
    return ret;
  }

  state->accel_rate = (state->accel_req != 0U) ? accel : 0U;
  state->gyro_rate = gyro;

  if (prv_has_irq() && prv_fifo_frame_size() != 0U) {
    state->fifo_frames = pbl_sensor_latency_to_frames(
        state->latency_us, prv_rate_us(prv_fifo_rate()), prv_batch_max());
  }

  ret = prv_configure_fifo();
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(LSM6DS3TRC_REG_INT1_CTRL,
                  (state->fifo_frames != 0U) ? LSM6DS3TRC_INT1_CTRL_FTH : 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(LSM6DS3TRC_REG_TAP_CFG, state->shake ? LSM6DS3TRC_TAP_CFG_INT_EN : 0U);
  if (ret != 0) {
    return ret;
  }

  return prv_write(LSM6DS3TRC_REG_MD1_CFG, state->shake ? LSM6DS3TRC_MD1_CFG_INT1_WU : 0U);
}

static void prv_check_motion(void) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;
  uint8_t src;
  int ret;

  ret = prv_read(LSM6DS3TRC_REG_WAKE_UP_SRC, &src, 1U);
  if (ret != 0) {
    return;
  }

  if ((src & LSM6DS3TRC_WAKE_UP_SRC_WU) == 0U) {
    state->motion_active = false;
    return;
  }

  if (state->motion_active) {
    return;
  }

  state->motion_active = true;

  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = ((src & LSM6DS3TRC_WAKE_UP_SRC_X) != 0U)   ? PBL_SENSOR_MOD_X
           : ((src & LSM6DS3TRC_WAKE_UP_SRC_Y) != 0U) ? PBL_SENSOR_MOD_Y
                                                      : PBL_SENSOR_MOD_Z,
    // The part does not tell it
    .direction = 1,
    .timestamp_us = pbl_uptime_us(),
  };

  pbl_sensor_report_event(&s_dev->sensor, &event);
}

static void prv_service(void) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;

  pbl_sensor_lock(&s_dev->sensor);

  if (state->fifo_frames != 0U) {
    (void)prv_drain();
  }

  if (state->shake) {
    prv_check_motion();
  }

  if (state->fifo_frames != 0U || state->shake) {
    // Sources are level: no edge comes while one stays asserted
    if (pbl_gpio_get(&s_dev->int1_in) > 0) {
      const uint8_t rate = PBL_MAX(prv_fifo_rate(), state->shake ? LSM6DS3TRC_SHAKE_RATE : 0U);

      (void)pbl_delayed_work_reschedule(
          &pbl_sys_workq_high, &state->recheck,
          PBL_TICKS(pbl_ms_to_ticks(PBL_DIV_ROUND_UP(prv_rate_us(rate), 1000U))));
    } else {
      state->motion_active = false;
    }
  }

  pbl_sensor_unlock(&s_dev->sensor);
}

static void prv_work_fn(struct pbl_work *work) {
  prv_service();
}

static void prv_irq_handler(void *arg) {
  (void)pbl_work_submit(&pbl_sys_workq_high, &s_dev->state->work);
}

// Wake-up threshold steps of the range / 64, in mm/s2 as a fraction
#define LSM6DS3TRC_WK_STEP_DEN ((int64_t)LSM6DS3TRC_WK_THS_STEP * 20000)

static int64_t prv_wk_step_num(void) {
  return (int64_t)s_range_mg[s_dev->state->range] * 196133;
}

//! Program the lowest wake-up threshold not below the one requested
static int prv_write_shake_threshold(void) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;
  const int64_t step_num = prv_wk_step_num();
  int64_t raw;

  raw = ((int64_t)state->shake_mm_s2 * LSM6DS3TRC_WK_STEP_DEN + step_num - 1) / step_num;
  raw = PBL_CLAMP(raw, 1, LSM6DS3TRC_WK_THS_MAX);

  state->shake_applied_mm_s2 =
      (int32_t)((raw * step_num + LSM6DS3TRC_WK_STEP_DEN / 2) / LSM6DS3TRC_WK_STEP_DEN);

  return prv_write(LSM6DS3TRC_REG_WAKE_UP_THS, (uint8_t)raw);
}

static bool prv_reset_done(int *err) {
  uint8_t ctrl;

  *err = prv_read(LSM6DS3TRC_REG_CTRL3_C, &ctrl, 1U);

  return *err != 0 || (ctrl & LSM6DS3TRC_CTRL3_C_SW_RESET) == 0U;
}

static int prv_probe(void) {
  uint8_t id;
  int err;
  int ret;

  pbl_sleep_ms(LSM6DS3TRC_BOOT_MS);

  ret = prv_read(LSM6DS3TRC_REG_WHO_AM_I, &id, 1U);
  if (ret != 0) {
    return -ENODEV;
  }

  if (id != LSM6DS3TRC_WHO_AM_I) {
    PBL_LOG_ERR("Unexpected id: 0x%02x!=0x%02x", id, LSM6DS3TRC_WHO_AM_I);
    return -ENODEV;
  }

  ret = prv_write(LSM6DS3TRC_REG_CTRL3_C, LSM6DS3TRC_CTRL3_C_SW_RESET | LSM6DS3TRC_CTRL3_C_IF_INC);
  if (ret != 0) {
    return ret;
  }

  ret = PBL_POLL_SLEEP_MS(prv_reset_done(&err), 1U, LSM6DS3TRC_RESET_TIMEOUT_MS);
  if (ret != 0) {
    return ret;
  }

  if (err != 0) {
    return err;
  }

  ret = prv_write(LSM6DS3TRC_REG_CTRL3_C, LSM6DS3TRC_CTRL3_C_BDU | LSM6DS3TRC_CTRL3_C_IF_INC);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_shake_threshold();
  if (ret != 0 || !prv_has_irq()) {
    return ret;
  }

  ret = pbl_gpio_configure(&s_dev->int1_in, PBL_GPIO_INPUT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_intc_request(&s_dev->int1, prv_irq_handler, nullptr);
  if (ret != 0) {
    return ret;
  }

  return pbl_intc_enable(&s_dev->int1);
}

static int prv_init(const struct pbl_sensor *sensor) {
  struct pbl_lsm6ds3trc_state *state;
  int ret;

  s_dev = PBL_CONTAINER_OF(sensor, const struct pbl_lsm6ds3trc, sensor);
  state = s_dev->state;

  pbl_work_init(&state->work, prv_work_fn);
  pbl_delayed_work_init(&state->recheck, prv_work_fn);

  state->latency_us = PBL_SENSOR_LATENCY_NONE;
  state->range = LSM6DS3TRC_RANGE_DEFAULT;
  state->shake_mm_s2 = LSM6DS3TRC_SHAKE_DEFAULT_MM_S2;

  ret = pbl_regulator_enable(s_dev->supply);
  if (ret != 0) {
    return ret;
  }

  ret = prv_probe();
  if (ret != 0) {
    (void)pbl_regulator_disable(s_dev->supply);
  }

  return ret;
}

static int prv_set_rate(enum pbl_sensor_type type, int32_t *mhz) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;
  const bool gyro = type == PBL_SENSOR_ANGL_VEL;
  uint8_t *req = gyro ? &state->gyro_req : &state->accel_req;
  uint8_t rate = 0U;
  int ret;

  if (*mhz < 0) {
    return -EINVAL;
  }

  if (*mhz > 0) {
    rate = 1U;
    while (rate < LSM6DS3TRC_RATE_MAX && s_freqs_mhz[rate - 1U] < *mhz) {
      rate++;
    }
  }

  if (rate != *req) {
    // Report what was sampled with the configuration in effect
    (void)prv_drain();

    *req = rate;

    ret = prv_apply();
    if (ret != 0) {
      return ret;
    }
  }

  rate = gyro ? state->gyro_rate : state->accel_rate;
  *mhz = (rate == 0U) ? 0 : s_freqs_mhz[rate - 1U];

  return 0;
}

static int prv_set_range(int32_t *mm_s2) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;
  uint8_t range = 0U;
  int ret;

  while (range < PBL_ARRAY_SIZE(s_ranges_mm_s2) - 1U && s_ranges_mm_s2[range] < *mm_s2) {
    range++;
  }

  if (range != state->range) {
    (void)prv_drain();

    state->range = range;

    ret = prv_write_shake_threshold();
    if (ret != 0) {
      return ret;
    }

    ret = prv_apply();
    if (ret != 0) {
      return ret;
    }

    PBL_LOG_DBG("Set range to %" PRIu16 " mg", s_range_mg[range]);
  }

  *mm_s2 = s_ranges_mm_s2[state->range];

  return 0;
}

static int32_t prv_latency_applied(void) {
  const struct pbl_lsm6ds3trc_state *state = s_dev->state;

  if (state->fifo_frames == 0U) {
    return state->latency_us;
  }

  return (int32_t)(state->fifo_frames * prv_rate_us(prv_fifo_rate()));
}

static int prv_set_latency(int32_t *latency_us) {
  int ret;

  if (!prv_has_irq()) {
    return -ENOTSUP;
  }

  (void)prv_drain();

  s_dev->state->latency_us = (*latency_us < 0) ? PBL_SENSOR_LATENCY_NONE : *latency_us;

  ret = prv_apply();
  if (ret != 0) {
    return ret;
  }

  *latency_us = prv_latency_applied();

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (spec.type != PBL_SENSOR_ACCEL && spec.type != PBL_SENSOR_ANGL_VEL) {
        return -ENOTSUP;
      }
      return prv_set_rate(spec.type, val);
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      return prv_set_latency(val);
    case PBL_SENSOR_ATTR_RANGE:
      if (spec.type != PBL_SENSOR_ACCEL) {
        return -ENOTSUP;
      }
      return prv_set_range(val);
    case PBL_SENSOR_ATTR_BATCH_MAX:
      return -EACCES;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  const struct pbl_lsm6ds3trc_state *state = s_dev->state;
  uint8_t rate;

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (spec.type == PBL_SENSOR_ACCEL) {
        rate = state->accel_rate;
      } else if (spec.type == PBL_SENSOR_ANGL_VEL) {
        rate = state->gyro_rate;
      } else {
        return -ENOTSUP;
      }
      *val = (rate == 0U) ? 0 : s_freqs_mhz[rate - 1U];
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = prv_latency_applied();
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = (int32_t)prv_batch_max();
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
      if (spec.type != PBL_SENSOR_ACCEL) {
        return -ENOTSUP;
      }
      *val = s_ranges_mm_s2[state->range];
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (spec.type != PBL_SENSOR_ACCEL && spec.type != PBL_SENSOR_ANGL_VEL) {
        return -ENOTSUP;
      }
      *avail = (struct pbl_sensor_attr_avail){
        .kind = PBL_SENSOR_AVAIL_LIST,
        .num = LSM6DS3TRC_RATE_MAX,
        .vals = s_freqs_mhz,
      };
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
      if (spec.type != PBL_SENSOR_ACCEL) {
        return -ENOTSUP;
      }
      *avail = (struct pbl_sensor_attr_avail){
        .kind = PBL_SENSOR_AVAIL_LIST,
        .num = PBL_ARRAY_SIZE(s_ranges_mm_s2),
        .vals = s_ranges_mm_s2,
      };
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;

  if (type != PBL_SENSOR_EVENT_SHAKE || !prv_has_irq()) {
    return -ENOTSUP;
  }

  if (on == state->shake) {
    return 0;
  }

  (void)prv_drain();

  state->shake = on;
  state->motion_active = false;

  return prv_apply();
}

static int prv_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  struct pbl_lsm6ds3trc_state *state = s_dev->state;
  int ret;

  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  state->shake_mm_s2 = PBL_MAX(*val, 0);

  ret = prv_write_shake_threshold();
  if (ret != 0) {
    return ret;
  }

  *val = state->shake_applied_mm_s2;

  return 0;
}

static int prv_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  *val = s_dev->state->shake_applied_mm_s2;

  return 0;
}

static int prv_flush(const struct pbl_sensor *sensor) {
  return prv_drain();
}

static void prv_buf_ready(const struct pbl_sensor *sensor) {
  prv_service();
}

static bool prv_data_ready(uint8_t drdy, int *err) {
  uint8_t status = 0U;

  *err = prv_read(LSM6DS3TRC_REG_STATUS, &status, 1U);

  return *err != 0 || (status & drdy) != 0U;
}

//! Read the data registers of a sensor, powering it up for the measurement if it is not sampling
static int prv_read_type(bool gyro, uint8_t drdy, uint8_t reg, uint8_t *data, uint32_t len) {
  const struct pbl_lsm6ds3trc_state *state = s_dev->state;
  const bool running = gyro ? state->gyro_rate != 0U : (state->accel_rate != 0U || state->shake);
  int (*write)(uint8_t rate) = gyro ? prv_write_gyro : prv_write_accel;
  int err;
  int ret;

  if (running) {
    return prv_read(reg, data, len);
  }

  ret = write(LSM6DS3TRC_READ_RATE);
  if (ret != 0) {
    return ret;
  }

  ret = PBL_POLL_SLEEP_MS(prv_data_ready(drdy, &err), 1U, LSM6DS3TRC_DRDY_TIMEOUT_MS);
  if (ret == 0) {
    ret = err;
  }

  if (ret == 0) {
    ret = prv_read(reg, data, len);
  }

  err = write(0U);

  return (ret != 0) ? ret : err;
}

static int prv_sensor_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                           struct pbl_sensor_frame *frame) {
  int ret;

  switch (type) {
    case PBL_SENSOR_ACCEL:
      ret = prv_read_type(false, LSM6DS3TRC_STATUS_XLDA, LSM6DS3TRC_REG_OUT_XL, &frame->data[6],
                          LSM6DS3TRC_SENSOR_FRAME_SIZE);
      frame->chans = &s_imu_chans[s_dev->state->range][3];
      frame->num_chans = 3U;
      break;
    case PBL_SENSOR_ANGL_VEL:
      ret = prv_read_type(true, LSM6DS3TRC_STATUS_GDA, LSM6DS3TRC_REG_OUT_G, &frame->data[0],
                          LSM6DS3TRC_SENSOR_FRAME_SIZE);
      frame->chans = s_imu_chans[0];
      frame->num_chans = 3U;
      break;
    case PBL_SENSOR_TEMP:
      ret = prv_read_type(s_dev->state->gyro_rate != 0U, LSM6DS3TRC_STATUS_TDA,
                          LSM6DS3TRC_REG_OUT_TEMP, &frame->data[12], 2U);
      frame->chans = s_temp_chans;
      frame->num_chans = PBL_ARRAY_SIZE(s_temp_chans);
      break;
    default:
      return -ENOTSUP;
  }

  if (ret != 0) {
    return ret;
  }

  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

const struct pbl_sensor_ops pbl_lsm6ds3trc_ops = {
  .init = prv_init,
  .read = prv_sensor_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .attr_get_avail = prv_attr_get_avail,
  .set_event = prv_set_event,
  .event_attr_set = prv_event_attr_set,
  .event_attr_get = prv_event_attr_get,
  .flush = prv_flush,
  .buf_ready = prv_buf_ready,
};

#include PBL_DT_INSTANCES(st_lsm6ds3tr_c)
