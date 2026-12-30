/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/imu/bmi160.h>
#include <pbl/drivers/spi.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_imu_bmi160, CONFIG_DRIVER_SENSOR_IMU_LOG_LEVEL);

#define BMI160_REG_CHIP_ID      0x00U
#define BMI160_REG_PMU_STATUS   0x03U
#define BMI160_REG_DATA_GYR     0x0CU
#define BMI160_REG_STATUS       0x1BU
#define BMI160_REG_INT_STATUS0  0x1CU
#define BMI160_REG_TEMPERATURE  0x20U
#define BMI160_REG_FIFO_LENGTH  0x22U
#define BMI160_REG_FIFO_DATA    0x24U
#define BMI160_REG_ACC_CONF     0x40U
#define BMI160_REG_ACC_RANGE    0x41U
#define BMI160_REG_GYR_CONF     0x42U
#define BMI160_REG_GYR_RANGE    0x43U
#define BMI160_REG_FIFO_CONFIG0 0x46U
#define BMI160_REG_FIFO_CONFIG1 0x47U
#define BMI160_REG_INT_EN0      0x50U
#define BMI160_REG_INT_EN1      0x51U
#define BMI160_REG_INT_OUT_CTRL 0x53U
#define BMI160_REG_INT_LATCH    0x54U
#define BMI160_REG_INT_MAP0     0x55U
#define BMI160_REG_INT_MAP1     0x56U
#define BMI160_REG_INT_MAP2     0x57U
#define BMI160_REG_INT_MOTION0  0x5FU
#define BMI160_REG_INT_MOTION1  0x60U
#define BMI160_REG_PMU_TRIGGER  0x6CU
#define BMI160_REG_CMD          0x7EU
// Reserved: a read switches the interface to SPI
#define BMI160_REG_SPI_SELECT 0x7FU

#define BMI160_READ PBL_BIT(7)

#define BMI160_CHIP_ID 0xD1U

#define BMI160_CMD_ACC_PMU    0x10U
#define BMI160_CMD_GYR_PMU    0x14U
#define BMI160_CMD_FIFO_FLUSH 0xB0U
#define BMI160_CMD_SOFTRESET  0xB6U

#define BMI160_PMU_SUSPEND   0U
#define BMI160_PMU_NORMAL    1U
#define BMI160_PMU_LOW_POWER 2U

#define BMI160_PMU_STATUS_ACC_MASK PBL_GENMASK(5, 4)
#define BMI160_PMU_STATUS_GYR_MASK PBL_GENMASK(3, 2)

#define BMI160_STATUS_DRDY_ACC PBL_BIT(7)
#define BMI160_STATUS_DRDY_GYR PBL_BIT(6)

#define BMI160_INT_STATUS0_ANYM PBL_BIT(2)

#define BMI160_INT_STATUS2_ANYM_SIGN    PBL_BIT(3)
#define BMI160_INT_STATUS2_ANYM_FIRST_Z PBL_BIT(2)
#define BMI160_INT_STATUS2_ANYM_FIRST_Y PBL_BIT(1)

#define BMI160_FIFO_LENGTH_MASK PBL_GENMASK(10, 0)

#define BMI160_FIFO_CONFIG1_GYR_EN PBL_BIT(7)
#define BMI160_FIFO_CONFIG1_ACC_EN PBL_BIT(6)

// Watermark unit, in bytes
#define BMI160_FIFO_WM_UNIT 4U

// Normal filter mode
#define BMI160_ACC_CONF_BWP_NORMAL PBL_FIELD_PREP(PBL_GENMASK(6, 4), 2U)
#define BMI160_GYR_CONF_BWP_NORMAL PBL_FIELD_PREP(PBL_GENMASK(5, 4), 2U)
#define BMI160_CONF_ODR_MASK       PBL_GENMASK(3, 0)

// Undersampling, without averaging, for the low-power mode
#define BMI160_ACC_CONF_US PBL_BIT(7)

#define BMI160_INT_EN0_ANYM_XYZ PBL_GENMASK(2, 0)
#define BMI160_INT_EN1_FWM      PBL_BIT(6)

#define BMI160_INT_MAP0_INT1_ANYM PBL_BIT(2)
#define BMI160_INT_MAP2_INT2_ANYM PBL_BIT(2)
#define BMI160_INT_MAP1_INT1_FWM  PBL_BIT(6)
#define BMI160_INT_MAP1_INT2_FWM  PBL_BIT(2)

// INT_OUT_CTRL bits of a pin, shifted by 4 for INT2
#define BMI160_INT_OUT_EN PBL_BIT(3)
#define BMI160_INT_OUT_OD PBL_BIT(2)
#define BMI160_INT_OUT_HI PBL_BIT(1)

// Anymotion after 4 consecutive samples over the threshold
#define BMI160_INT_MOTION0_ANYM_DUR_4 0x03U

#define BMI160_ANYM_THS_MAX     255
#define BMI160_ANYM_THS_DEFAULT 0x14U

// Command and register write spacing, in suspend and in normal mode
#define BMI160_WRITE_DELAY_SUSPEND_US 450U
#define BMI160_WRITE_DELAY_NORMAL_US  2U

#define BMI160_SOFTRESET_DELAY_MS 2U
#define BMI160_ACC_STARTUP_MS     4U
#define BMI160_GYR_STARTUP_MS     80U
#define BMI160_DRDY_TIMEOUT_MS    100U

// ODR codes from 5 (12.5 Hz) up, 100 Hz times 2^(code - 8)
#define BMI160_ODR_CODE_MIN 5U
static const int32_t s_freqs_mhz[] = {12500,  25000,  50000,   100000, 200000,
                                      400000, 800000, 1600000, 3200000};

// Accelerometer rates from 12.5 to 1600 Hz, gyroscope rates from 25 to 3200 Hz
#define BMI160_ACC_RATE_MAX 8U
#define BMI160_GYR_RATE_MIN 2U
#define BMI160_GYR_RATE_MAX 9U

// Accelerometer rate kept for shake detection alone, 25 Hz
#define BMI160_SHAKE_RATE 2U
// Fastest accelerometer rate run in low-power mode, 100 Hz
#define BMI160_ACC_LP_RATE_MAX 4U

// Counts to um/s2 at a range in mg, 1 mg being 9806.65 um/s2 = 196133 / 20
#define BMI160_UMS2_NUM(mg) (((mg) / 10) * 196133)
#define BMI160_UMS2_DEN     (2 * 32768)

#define BMI160_MG_TO_MM_S2(mg) ((int32_t)(((mg) * 196133LL + 10000) / 20000))

#define BMI160_ACC_CHAN(mod, offset, mg)                                                     \
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, mod, offset, PBL_SENSOR_FMT_S16_LE, BMI160_UMS2_NUM(mg), \
                  BMI160_UMS2_DEN, -6, 0)

#define BMI160_ACC_CHANS(offset, mg)                       \
  BMI160_ACC_CHAN(PBL_SENSOR_MOD_X, (offset), mg),         \
      BMI160_ACC_CHAN(PBL_SENSOR_MOD_Y, (offset) + 2, mg), \
      BMI160_ACC_CHAN(PBL_SENSOR_MOD_Z, (offset) + 4, mg)

// Counts to urad/s at a range in dps, 1 dps being pi/180 rad/s ~ 17453 urad/s
#define BMI160_GYR_CHAN(mod, offset)                                       \
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, mod, offset, PBL_SENSOR_FMT_S16_LE, \
                  CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS * 17453, 32768, -6, 0)

#define BMI160_GYR_CHANS                                                      \
  BMI160_GYR_CHAN(PBL_SENSOR_MOD_X, 0), BMI160_GYR_CHAN(PBL_SENSOR_MOD_Y, 2), \
      BMI160_GYR_CHAN(PBL_SENSOR_MOD_Z, 4)

// 0 is 23 degC, 512 counts per K
#define BMI160_TEMP_CHAN                                                                         \
  PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 12, PBL_SENSOR_FMT_S16_LE, 1000000, 512, \
                  -6, 23000000)

#define BMI160_GYR_RANGE_REG                               \
  ((CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 1000)  ? 1U \
   : (CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 500) ? 2U \
   : (CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 250) ? 3U \
   : (CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 125) ? 4U \
                                                      : 0U)

static_assert(CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 125 ||
                  CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 250 ||
                  CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 500 ||
                  CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 1000 ||
                  CONFIG_SENSOR_IMU_BMI160_GYRO_SCALE_DPS == 2000,
              "gyroscope scale of 125, 250, 500, 1000 or 2000 dps");

// Ranges, ascending; 4 g by default
#define BMI160_RANGE_DEFAULT    1U
#define BMI160_RANGE_DEFAULT_MG 4000
static const uint16_t s_range_mg[] = {2000U, 4000U, 8000U, 16000U};
static const int32_t s_ranges_mm_s2[] = {
  BMI160_MG_TO_MM_S2(2000), BMI160_MG_TO_MM_S2(4000), BMI160_MG_TO_MM_S2(8000),
  BMI160_MG_TO_MM_S2(16000)
};
static const uint8_t s_range_reg[] = {0x03U, 0x05U, 0x08U, 0x0CU};

// Angular velocity then acceleration: the data registers, and the FIFO frames of both
#define BMI160_IMU_CHANS(mg) {BMI160_GYR_CHANS, BMI160_ACC_CHANS(6, mg)}

static const struct pbl_sensor_chan s_imu_chans[][6] = {
  BMI160_IMU_CHANS(2000), BMI160_IMU_CHANS(4000), BMI160_IMU_CHANS(8000), BMI160_IMU_CHANS(16000)
};

// FIFO frames of the accelerometer alone
static const struct pbl_sensor_chan s_acc_chans[][3] = {
  {BMI160_ACC_CHANS(0, 2000)},
  {BMI160_ACC_CHANS(0, 4000)},
  {BMI160_ACC_CHANS(0, 8000)},
  {BMI160_ACC_CHANS(0, 16000)},
};

static const struct pbl_sensor_chan s_temp_chans[] = {BMI160_TEMP_CHAN};

const struct pbl_sensor_chan pbl_bmi160_chans[] = {
  BMI160_GYR_CHANS, BMI160_ACC_CHANS(6, BMI160_RANGE_DEFAULT_MG), BMI160_TEMP_CHAN
};

// The single instance, for interrupt and work contexts
static const struct pbl_bmi160 *s_dev;

static int prv_read(uint8_t reg, void *data, uint32_t len) {
  const uint8_t addr = reg | BMI160_READ;
  int ret;

  ret = pbl_spi_write_read(&s_dev->spi, &addr, 1U, data, len);
  if (ret != 0) {
    PBL_LOG_ERR("Could not read register 0x%02x (%d)", reg, ret);
  }

  return ret;
}

static int prv_write(uint8_t reg, uint8_t val) {
  const uint8_t buf[] = {reg, val};
  int ret;

  ret = pbl_spi_write(&s_dev->spi, buf, sizeof(buf));
  if (ret != 0) {
    PBL_LOG_ERR("Could not write register 0x%02x (%d)", reg, ret);
    return ret;
  }

  if (s_dev->state->acc_pmu == BMI160_PMU_NORMAL || s_dev->state->gyr_pmu == BMI160_PMU_NORMAL) {
    pbl_busy_wait_us(BMI160_WRITE_DELAY_NORMAL_US);
  } else {
    pbl_sleep_us(BMI160_WRITE_DELAY_SUSPEND_US);
  }

  return 0;
}

static int prv_update(uint8_t reg, uint8_t mask, uint8_t val) {
  uint8_t cur;
  int ret;

  ret = prv_read(reg, &cur, 1U);
  if (ret != 0) {
    return ret;
  }

  return prv_write(reg, (uint8_t)((cur & ~mask) | (val & mask)));
}

static int prv_select_spi(void) {
  uint8_t discard;
  int ret;

  ret = prv_read(BMI160_REG_SPI_SELECT, &discard, 1U);
  if (ret != 0) {
    return ret;
  }

  // Needed after power-on
  pbl_sleep_ms(2U);

  return 0;
}

static int prv_set_pmu(bool gyro, uint8_t mode) {
  const uint8_t mask = gyro ? BMI160_PMU_STATUS_GYR_MASK : BMI160_PMU_STATUS_ACC_MASK;
  uint8_t *cur = gyro ? &s_dev->state->gyr_pmu : &s_dev->state->acc_pmu;
  uint8_t status = 0U;
  int err = 0;
  int ret;

  if (*cur == mode) {
    return 0;
  }

  ret = prv_write(BMI160_REG_CMD, (gyro ? BMI160_CMD_GYR_PMU : BMI160_CMD_ACC_PMU) | mode);
  if (ret != 0) {
    return ret;
  }

  if (mode != BMI160_PMU_SUSPEND) {
    pbl_sleep_ms(gyro ? BMI160_GYR_STARTUP_MS : BMI160_ACC_STARTUP_MS);
  }

  ret = PBL_POLL_SLEEP_MS((err = prv_read(BMI160_REG_PMU_STATUS, &status, 1U)) != 0 ||
                              PBL_FIELD_GET(mask, status) == mode,
                          1, BMI160_DRDY_TIMEOUT_MS);
  if (ret != 0) {
    PBL_LOG_ERR("Could not set the %s power mode", gyro ? "gyroscope" : "accelerometer");
    return ret;
  }

  if (err != 0) {
    return err;
  }

  *cur = mode;

  return 0;
}

static uint32_t prv_rate_us(uint8_t rate) {
  return (rate == 0U) ? 0U : pbl_sensor_mhz_to_us(s_freqs_mhz[rate - 1U]);
}

//! Bring the accelerometer from low-power to normal mode, as the FIFO is only consumed and the
//! interrupt status only updated in normal mode
static int prv_wake(uint8_t *prev) {
  *prev = s_dev->state->acc_pmu;
  if (*prev != BMI160_PMU_LOW_POWER) {
    return 0;
  }

  return prv_set_pmu(false, BMI160_PMU_NORMAL);
}

//! Return the accelerometer to the mode it was in before prv_wake()
static int prv_unwake(uint8_t prev) {
  if (prev != BMI160_PMU_LOW_POWER) {
    return 0;
  }

  return prv_set_pmu(false, BMI160_PMU_LOW_POWER);
}

static uint8_t prv_fifo_frame_size(void) {
  return ((s_dev->state->accel_req != 0U) ? BMI160_SENSOR_FRAME_SIZE : 0U) +
         ((s_dev->state->gyro_req != 0U) ? BMI160_SENSOR_FRAME_SIZE : 0U);
}

//! Most frames a batch buffer holds
static uint16_t prv_batch_max(void) {
  const uint8_t frame_size = prv_fifo_frame_size();

  return BMI160_BUF_SIZE / ((frame_size != 0U) ? frame_size : BMI160_SENSOR_FRAME_SIZE);
}

static bool prv_has_irq(void) {
  return pbl_irq_spec_is_connected(&s_dev->irq);
}

static void prv_batch_chans(const struct pbl_sensor_chan **chans, uint8_t *num) {
  const struct pbl_bmi160_state *state = s_dev->state;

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

//! Report what the FIFO holds, read in normal mode
static int prv_drain_fifo(void) {
  struct pbl_bmi160_state *state = s_dev->state;
  const uint8_t frame_size = prv_fifo_frame_size();
  uint16_t len;
  uint16_t size;
  uint8_t *buf;
  uint8_t raw[2];
  int ret;

  if (state->fifo_frames == 0U || frame_size == 0U) {
    return 0;
  }

  ret = prv_read(BMI160_REG_FIFO_LENGTH, raw, sizeof(raw));
  if (ret != 0) {
    return ret;
  }

  const uint64_t now_us = pbl_uptime_us();

  len = PBL_FIELD_GET(BMI160_FIFO_LENGTH_MASK, pbl_get_le16(raw));
  if (len < frame_size) {
    return 0;
  }

  buf = pbl_sensor_buf_alloc(&s_dev->sensor, &size);
  if (buf == nullptr) {
    return -ENOMEM;
  }

  len = PBL_MIN(len, size);
  len -= len % frame_size;

  ret = prv_read(BMI160_REG_FIFO_DATA, buf, len);
  if (ret != 0) {
    pbl_sensor_buf_free(&s_dev->sensor, buf);
    return ret;
  }

  struct pbl_sensor_batch batch = {
    .data = buf,
    .stride = frame_size,
    .num_frames = len / frame_size,
    .timestamp_us = now_us,
    .interval_us = prv_rate_us(PBL_MAX(state->accel_rate, state->gyro_rate)),
  };

  prv_batch_chans(&batch.chans, &batch.num_chans);

  pbl_sensor_report(&s_dev->sensor, &batch);

  return 0;
}

//! Report what the FIFO holds
static int prv_drain(void) {
  uint8_t prev;
  int ret;

  if (s_dev->state->fifo_frames == 0U) {
    return 0;
  }

  ret = prv_wake(&prev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_drain_fifo();

  const int err = prv_unwake(prev);

  return (ret != 0) ? ret : err;
}

static bool prv_has_irq2(void) {
  return pbl_irq_spec_is_connected(&s_dev->irq2);
}

// The interrupt line wired to @p pin
static const struct pbl_irq_spec *prv_pin_irq(uint8_t pin) {
  return (pin == s_dev->int_pin) ? &s_dev->irq : &s_dev->irq2;
}

// The input reading back the level of @p pin
static const struct pbl_gpio *prv_pin_in(uint8_t pin) {
  return (pin == s_dev->int_pin) ? &s_dev->irq_in : &s_dev->irq2_in;
}

// The pins of the FIFO watermark and of motion
static uint8_t prv_fwm_pin(void) {
  return prv_has_irq2() ? BMI160_INT1 : s_dev->int_pin;
}

static uint8_t prv_anym_pin(void) {
  return prv_has_irq2() ? BMI160_INT2 : s_dev->int_pin;
}

// Output control of @p pin: driven whenever wired, so that the line never floats
static uint8_t prv_int_out(uint8_t pin) {
  uint8_t out;

  if (!pbl_irq_spec_is_connected(prv_pin_irq(pin))) {
    return 0U;
  }

  out = BMI160_INT_OUT_EN;
  if (s_dev->open_drain) {
    out |= BMI160_INT_OUT_OD;
  }
  if ((prv_pin_irq(pin)->type & (PBL_IRQ_TYPE_EDGE_FALLING | PBL_IRQ_TYPE_LEVEL_LOW)) == 0U) {
    out |= BMI160_INT_OUT_HI;
  }

  return (uint8_t)(out << ((pin == BMI160_INT2) ? 4U : 0U));
}

//! Route the interrupt sources in use to the pins: both to the one wired, or the FIFO watermark to
//! INT1 and motion to INT2 when both are
static int prv_configure_irq(void) {
  const struct pbl_bmi160_state *state = s_dev->state;
  const bool fwm = state->fifo_frames != 0U;
  const uint8_t fwm_pin = prv_fwm_pin();
  const uint8_t anym_pin = prv_anym_pin();
  int ret;

  ret = prv_update(BMI160_REG_INT_EN1, BMI160_INT_EN1_FWM, fwm ? BMI160_INT_EN1_FWM : 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_update(BMI160_REG_INT_MAP1, BMI160_INT_MAP1_INT1_FWM | BMI160_INT_MAP1_INT2_FWM,
                   !fwm                       ? 0U
                   : (fwm_pin == BMI160_INT2) ? BMI160_INT_MAP1_INT2_FWM
                                              : BMI160_INT_MAP1_INT1_FWM);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(BMI160_REG_INT_EN0, state->shake ? BMI160_INT_EN0_ANYM_XYZ : 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_update(BMI160_REG_INT_MAP0, BMI160_INT_MAP0_INT1_ANYM,
                   (state->shake && anym_pin == BMI160_INT1) ? BMI160_INT_MAP0_INT1_ANYM : 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_update(BMI160_REG_INT_MAP2, BMI160_INT_MAP2_INT2_ANYM,
                   (state->shake && anym_pin == BMI160_INT2) ? BMI160_INT_MAP2_INT2_ANYM : 0U);
  if (ret != 0) {
    return ret;
  }

  return prv_write(BMI160_REG_INT_OUT_CTRL, prv_int_out(BMI160_INT1) | prv_int_out(BMI160_INT2));
}

//! Apply the requested rates, FIFO and interrupt sources
static int prv_apply(void) {
  struct pbl_bmi160_state *state = s_dev->state;
  uint8_t accel = state->accel_req;
  uint8_t gyro = state->gyro_req;
  uint8_t acc_pmu = BMI160_PMU_SUSPEND;
  uint8_t frame_size;
  uint8_t fifo = 0U;
  int ret;

  // Without headers, the types in the FIFO sample at one rate
  if (accel != 0U && gyro != 0U) {
    accel = PBL_CLAMP(PBL_MAX(accel, gyro), BMI160_GYR_RATE_MIN, BMI160_ACC_RATE_MAX);
    gyro = accel;
  }

  if (accel == 0U && state->shake) {
    accel = BMI160_SHAKE_RATE;
  }

  // Low-power mode, undersampled, while the gyroscope is off
  if (accel != 0U) {
    acc_pmu =
        (gyro == 0U && accel <= BMI160_ACC_LP_RATE_MAX) ? BMI160_PMU_LOW_POWER : BMI160_PMU_NORMAL;

    // Change modes through suspend, configured for the new one
    if (state->acc_pmu != BMI160_PMU_SUSPEND && state->acc_pmu != acc_pmu) {
      ret = prv_set_pmu(false, BMI160_PMU_SUSPEND);
      if (ret != 0) {
        return ret;
      }
    }

    ret = prv_write(
        BMI160_REG_ACC_CONF,
        ((acc_pmu == BMI160_PMU_LOW_POWER) ? BMI160_ACC_CONF_US : BMI160_ACC_CONF_BWP_NORMAL) |
            PBL_FIELD_PREP(BMI160_CONF_ODR_MASK, BMI160_ODR_CODE_MIN + accel - 1U));
    if (ret != 0) {
      return ret;
    }
  }

  if (gyro != 0U) {
    ret = prv_write(BMI160_REG_GYR_CONF,
                    BMI160_GYR_CONF_BWP_NORMAL |
                        PBL_FIELD_PREP(BMI160_CONF_ODR_MASK, BMI160_ODR_CODE_MIN + gyro - 1U));
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_set_pmu(false, acc_pmu);
  if (ret != 0) {
    return ret;
  }

  ret = prv_set_pmu(true, (gyro != 0U) ? BMI160_PMU_NORMAL : BMI160_PMU_SUSPEND);
  if (ret != 0) {
    return ret;
  }

  state->accel_rate = state->accel_req != 0U ? accel : 0U;
  state->gyro_rate = gyro;

  frame_size = prv_fifo_frame_size();
  state->fifo_frames = 0U;
  if (prv_has_irq() && frame_size != 0U) {
    state->fifo_frames = pbl_sensor_latency_to_frames(
        state->latency_us, prv_rate_us(PBL_MAX(state->accel_rate, state->gyro_rate)),
        prv_batch_max());
  }

  if (state->fifo_frames != 0U) {
    if (state->accel_req != 0U) {
      fifo |= BMI160_FIFO_CONFIG1_ACC_EN;
    }
    if (state->gyro_req != 0U) {
      fifo |= BMI160_FIFO_CONFIG1_GYR_EN;
    }

    ret = prv_write(BMI160_REG_FIFO_CONFIG0,
                    (uint8_t)PBL_MAX(1U, (state->fifo_frames * frame_size) / BMI160_FIFO_WM_UNIT));
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_write(BMI160_REG_FIFO_CONFIG1, fifo);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(BMI160_REG_CMD, BMI160_CMD_FIFO_FLUSH);
  if (ret != 0) {
    return ret;
  }

  return prv_configure_irq();
}

//! Report what was sampled with the configuration in effect, before changing it
static void prv_drain_before_change(void) {
  if (s_dev->state->fifo_frames != 0U) {
    (void)prv_drain();
  }
}

static void prv_check_motion(void) {
  struct pbl_bmi160_state *state = s_dev->state;
  uint8_t status[3];
  int ret;

  ret = prv_read(BMI160_REG_INT_STATUS0, status, sizeof(status));
  if (ret != 0) {
    return;
  }

  if ((status[0] & BMI160_INT_STATUS0_ANYM) == 0U) {
    state->motion_active = false;
    return;
  }

  if (state->motion_active) {
    return;
  }

  state->motion_active = true;

  const uint8_t s2 = status[2];
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = ((s2 & BMI160_INT_STATUS2_ANYM_FIRST_Z) != 0U)   ? PBL_SENSOR_MOD_Z
           : ((s2 & BMI160_INT_STATUS2_ANYM_FIRST_Y) != 0U) ? PBL_SENSOR_MOD_Y
                                                            : PBL_SENSOR_MOD_X,
    .direction = ((s2 & BMI160_INT_STATUS2_ANYM_SIGN) != 0U) ? -1 : 1,
    .timestamp_us = pbl_uptime_us(),
  };

  pbl_sensor_report_event(&s_dev->sensor, &event);
}

static void prv_service(void) {
  struct pbl_bmi160_state *state = s_dev->state;

  uint8_t prev;

  pbl_sensor_lock(&s_dev->sensor);

  if ((state->fifo_frames != 0U || state->shake) && prv_wake(&prev) == 0) {
    if (state->fifo_frames != 0U) {
      (void)prv_drain();
    }

    if (state->shake) {
      prv_check_motion();
    }

    (void)prv_unwake(prev);
  }

  // Sources are level: no edge comes while one stays asserted
  if ((state->fifo_frames != 0U && pbl_gpio_get(prv_pin_in(prv_fwm_pin())) > 0) ||
      (state->shake && pbl_gpio_get(prv_pin_in(prv_anym_pin())) > 0)) {
    const uint8_t rate = PBL_MAX(PBL_MAX(state->accel_rate, state->gyro_rate),
                                 state->shake ? BMI160_SHAKE_RATE : 0U);

    pbl_delayed_work_reschedule(
        &pbl_sys_workq_high, &state->recheck,
        PBL_TICKS(pbl_ms_to_ticks(PBL_DIV_ROUND_UP(prv_rate_us(rate), 1000U))));
  }

  pbl_sensor_unlock(&s_dev->sensor);
}

static void prv_work_fn(struct pbl_work *work) {
  prv_service();
}

static void prv_irq_handler(void *arg) {
  pbl_work_submit(&pbl_sys_workq_high, &s_dev->state->work);
}

// Anymotion threshold steps of the range / 512, in mm/s2 as a fraction
#define BMI160_ANYM_STEP_DEN (512LL * 20000)

static int64_t prv_anym_step_num(void) {
  return (int64_t)s_range_mg[s_dev->state->range] * 196133;
}

static int32_t prv_anym_mm_s2(uint8_t raw) {
  return (int32_t)((raw * prv_anym_step_num() + BMI160_ANYM_STEP_DEN / 2) / BMI160_ANYM_STEP_DEN);
}

//! Program the lowest anymotion threshold not below the one requested
static int prv_write_shake_threshold(void) {
  struct pbl_bmi160_state *state = s_dev->state;
  const int64_t step_num = prv_anym_step_num();
  int64_t raw;

  raw = ((int64_t)state->shake_mm_s2 * BMI160_ANYM_STEP_DEN + step_num - 1) / step_num;
  raw = PBL_CLAMP(raw, 0, BMI160_ANYM_THS_MAX);

  state->shake_applied_mm_s2 = prv_anym_mm_s2((uint8_t)raw);

  return prv_write(BMI160_REG_INT_MOTION1, (uint8_t)raw);
}

static int prv_irq_setup(const struct pbl_irq_spec *irq, const struct pbl_gpio *in) {
  int ret;

  ret = pbl_gpio_configure(in, PBL_GPIO_INPUT);
  if (ret != 0) {
    PBL_LOG_ERR("Could not configure the interrupt input (%d)", ret);
    return ret;
  }

  ret = pbl_intc_request(irq, prv_irq_handler, nullptr);
  if (ret != 0) {
    PBL_LOG_ERR("Could not request the interrupt (%d)", ret);
    return ret;
  }

  ret = pbl_intc_enable(irq);
  if (ret != 0) {
    PBL_LOG_ERR("Could not enable the interrupt (%d)", ret);
  }

  return ret;
}

static int prv_init(const struct pbl_sensor *sensor) {
  struct pbl_bmi160_state *state;
  uint8_t id;
  int ret;

  s_dev = PBL_CONTAINER_OF(sensor, const struct pbl_bmi160, sensor);
  state = s_dev->state;

  pbl_work_init(&state->work, prv_work_fn);
  pbl_delayed_work_init(&state->recheck, prv_work_fn);

  state->latency_us = PBL_SENSOR_LATENCY_NONE;
  state->range = BMI160_RANGE_DEFAULT;
  state->acc_pmu = BMI160_PMU_SUSPEND;
  state->gyr_pmu = BMI160_PMU_SUSPEND;
  state->shake_mm_s2 = prv_anym_mm_s2(BMI160_ANYM_THS_DEFAULT);
  state->shake_applied_mm_s2 = state->shake_mm_s2;

  ret = pbl_spi_setup(&s_dev->spi);
  if (ret != 0) {
    return ret;
  }

  ret = prv_select_spi();
  if (ret != 0) {
    return -ENODEV;
  }

  ret = prv_read(BMI160_REG_CHIP_ID, &id, 1U);
  if (ret != 0) {
    return -ENODEV;
  }

  if (id != BMI160_CHIP_ID) {
    PBL_LOG_ERR("Unexpected id: 0x%02x!=0x%02x", id, BMI160_CHIP_ID);
    return -ENODEV;
  }

  ret = prv_write(BMI160_REG_CMD, BMI160_CMD_SOFTRESET);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(BMI160_SOFTRESET_DELAY_MS);

  // The reset selects I2C again
  ret = prv_select_spi();
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(BMI160_REG_ACC_RANGE, s_range_reg[state->range]);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(BMI160_REG_GYR_RANGE, BMI160_GYR_RANGE_REG);
  if (ret != 0) {
    return ret;
  }

  // An anymotion interrupt does not power the gyroscope up
  ret = prv_write(BMI160_REG_PMU_TRIGGER, 0x00U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(BMI160_REG_INT_MOTION0, BMI160_INT_MOTION0_ANYM_DUR_4);
  if (ret != 0) {
    return ret;
  }

  // Non-latched
  ret = prv_write(BMI160_REG_INT_LATCH, 0x00U);
  if (ret != 0) {
    return ret;
  }

  if (!prv_has_irq()) {
    return 0;
  }

  ret = prv_irq_setup(&s_dev->irq, &s_dev->irq_in);
  if (ret != 0 || !prv_has_irq2()) {
    return ret;
  }

  return prv_irq_setup(&s_dev->irq2, &s_dev->irq2_in);
}

static int prv_set_rate(enum pbl_sensor_type type, int32_t *mhz) {
  struct pbl_bmi160_state *state = s_dev->state;
  const bool gyro = type == PBL_SENSOR_ANGL_VEL;
  const uint8_t min = gyro ? BMI160_GYR_RATE_MIN : 1U;
  const uint8_t max = gyro ? BMI160_GYR_RATE_MAX : BMI160_ACC_RATE_MAX;
  uint8_t *req = gyro ? &state->gyro_req : &state->accel_req;
  uint8_t rate = 0U;
  int ret;

  if (*mhz < 0) {
    return -EINVAL;
  }

  if (*mhz > 0) {
    rate = min;
    while (rate < max && s_freqs_mhz[rate - 1U] < *mhz) {
      rate++;
    }
  }

  if (rate != *req) {
    prv_drain_before_change();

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
  struct pbl_bmi160_state *state = s_dev->state;
  uint8_t range = 0U;
  int ret;

  while (range < PBL_ARRAY_SIZE(s_ranges_mm_s2) - 1U && s_ranges_mm_s2[range] < *mm_s2) {
    range++;
  }

  if (range != state->range) {
    prv_drain_before_change();

    ret = prv_write(BMI160_REG_ACC_RANGE, s_range_reg[range]);
    if (ret != 0) {
      return ret;
    }

    state->range = range;

    ret = prv_write(BMI160_REG_CMD, BMI160_CMD_FIFO_FLUSH);
    if (ret != 0) {
      return ret;
    }

    if (state->shake) {
      ret = prv_write_shake_threshold();
      if (ret != 0) {
        return ret;
      }
    }

    PBL_LOG_DBG("Set range to %" PRIu16 " mg", s_range_mg[range]);
  }

  *mm_s2 = s_ranges_mm_s2[state->range];

  return 0;
}

static int32_t prv_latency_applied(void) {
  const struct pbl_bmi160_state *state = s_dev->state;

  if (state->fifo_frames == 0U) {
    return state->latency_us;
  }

  return (int32_t)(state->fifo_frames * prv_rate_us(PBL_MAX(state->accel_rate, state->gyro_rate)));
}

static int prv_set_latency(int32_t *latency_us) {
  struct pbl_bmi160_state *state = s_dev->state;
  int ret;

  if (!prv_has_irq()) {
    return -ENOTSUP;
  }

  prv_drain_before_change();

  state->latency_us = (*latency_us < 0) ? PBL_SENSOR_LATENCY_NONE : *latency_us;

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
  const struct pbl_bmi160_state *state = s_dev->state;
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
      if (spec.type == PBL_SENSOR_ACCEL) {
        *avail = (struct pbl_sensor_attr_avail){
          .kind = PBL_SENSOR_AVAIL_LIST,
          .num = BMI160_ACC_RATE_MAX,
          .vals = s_freqs_mhz,
        };
        return 0;
      }
      if (spec.type == PBL_SENSOR_ANGL_VEL) {
        *avail = (struct pbl_sensor_attr_avail){
          .kind = PBL_SENSOR_AVAIL_LIST,
          .num = BMI160_GYR_RATE_MAX - BMI160_GYR_RATE_MIN + 1U,
          .vals = &s_freqs_mhz[BMI160_GYR_RATE_MIN - 1U],
        };
        return 0;
      }
      return -ENOTSUP;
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
  struct pbl_bmi160_state *state = s_dev->state;
  int ret;

  if (type != PBL_SENSOR_EVENT_SHAKE) {
    return -ENOTSUP;
  }

  if (!prv_has_irq()) {
    return -ENOTSUP;
  }

  if (on == state->shake) {
    return 0;
  }

  prv_drain_before_change();

  state->shake = on;
  state->motion_active = false;

  if (on) {
    ret = prv_write_shake_threshold();
    if (ret != 0) {
      return ret;
    }
  }

  return prv_apply();
}

static int prv_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  struct pbl_bmi160_state *state = s_dev->state;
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
  if (s_dev->state->fifo_frames == 0U) {
    return 0;
  }

  return prv_drain();
}

static void prv_buf_ready(const struct pbl_sensor *sensor) {
  prv_service();
}

//! Read the data registers of a sensor, powering it up for the measurement if not sampling, or
//! up to normal mode if @p normal
static int prv_read_type(bool gyro, uint8_t reg, uint8_t *data, uint32_t len, bool normal) {
  const uint8_t drdy = gyro ? BMI160_STATUS_DRDY_GYR : BMI160_STATUS_DRDY_ACC;
  const uint8_t prev = gyro ? s_dev->state->gyr_pmu : s_dev->state->acc_pmu;
  const bool running = normal ? (prev == BMI160_PMU_NORMAL) : (prev != BMI160_PMU_SUSPEND);
  uint8_t status = 0U;
  int err = 0;
  int ret;

  if (!running) {
    ret = prv_set_pmu(gyro, BMI160_PMU_NORMAL);
    if (ret != 0) {
      return ret;
    }

    ret = PBL_POLL_SLEEP_MS(
        (err = prv_read(BMI160_REG_STATUS, &status, 1U)) != 0 || (status & drdy) != 0U, 1,
        BMI160_DRDY_TIMEOUT_MS);
    if (ret == 0) {
      ret = err;
    }
  } else {
    ret = 0;
  }

  if (ret == 0) {
    ret = prv_read(reg, data, len);
  }

  if (!running) {
    err = prv_set_pmu(gyro, prev);
    if (ret == 0) {
      ret = err;
    }
  }

  return ret;
}

static int prv_sensor_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                           struct pbl_sensor_frame *frame) {
  int ret;

  switch (type) {
    case PBL_SENSOR_ACCEL:
      ret = prv_read_type(false, BMI160_REG_DATA_GYR + 6U, &frame->data[6], 6U, false);
      frame->chans = &s_imu_chans[s_dev->state->range][3];
      frame->num_chans = 3U;
      break;
    case PBL_SENSOR_ANGL_VEL:
      ret = prv_read_type(true, BMI160_REG_DATA_GYR, &frame->data[0], 6U, false);
      frame->chans = s_imu_chans[0];
      frame->num_chans = 3U;
      break;
    case PBL_SENSOR_TEMP:
      // Only valid with a sensor powered up
      ret = (s_dev->state->gyr_pmu == BMI160_PMU_NORMAL)
                ? prv_read(BMI160_REG_TEMPERATURE, &frame->data[12], 2U)
                : prv_read_type(false, BMI160_REG_TEMPERATURE, &frame->data[12], 2U, true);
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

const struct pbl_sensor_ops pbl_bmi160_ops = {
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

#include PBL_DT_INSTANCES(bosch_bmi160)
