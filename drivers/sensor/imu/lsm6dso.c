/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>

#include <pbl/analytics/analytics.h>
#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/imu/lsm6dso.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_imu_lsm6dso, CONFIG_DRIVER_SENSOR_IMU_LOG_LEVEL);

// The single instance, for interrupt and timer contexts
static const struct pbl_lsm6dso *s_dev;

// Implementation notes:
//
// - Gyroscope is unused; only the accelerometer is configured.
// - Frames are reported in the sensor axes; the class applies the mount matrix.
// - Peeking returns the last FIFO sample when sampling is active, otherwise a
//   single-shot measurement is performed.
// - Ultra-low-power mode (XL_ULP_EN) is always used (minimum power). It is
//   enabled once at init while the accelerometer is powered down (as required
//   by the datasheet) and never toggled afterwards. The gyroscope is never
//   enabled, so ULP is allowed.
// - ODR is limited to the [12.5, 208] Hz range (the ULP ODR range).
// - Shake detection uses 12.5Hz when no active sampling is ongoing.
// - Wake-up duration absolute time depends on the ODR, a parameter that can
//   be changed depending on the sampling interval configuration. Value is NOT
//   adjusted automatically when ODR changes, so it is possible to notice
//   sensitivity changes when changing sampling interval.
// - INT1 mixes level (FIFO threshold) and latched (wake-up) sources on a
//   rising-edge interrupt, so a pad latched HIGH yields no further edges: shake
//   events die and the pending interrupt blocks deep sleep. The work handler
//   re-checks the pad after servicing; a watchdog recovers the stream (FIFO
//   cadence while sampling, fixed-rate pad poll in shake-only mode).

// Time to wait after reset (us)
#define LSM6DSO_RESET_TIME_US 5

// DRDY polling parameters for single-shot peeks
#define LSM6DSO_DRDY_POLL_DELAY_MS   (5)   /* ms between data-ready polls */
#define LSM6DSO_DRDY_POLL_TIMEOUT_MS (100) /* max wait (~5x 20ms at 52Hz ODR) */

// FIFO threshold periods without a FIFO read before the stream is considered
// stalled (>1x to tolerate scheduling jitter), and threshold lower bound
#define LSM6DSO_STALL_MARGIN 2U
#define LSM6DSO_STALL_MIN_MS 1000U

// Max buffer-sized reads when draining the FIFO
#define LSM6DSO_DRAIN_CHUNKS_MAX 4U

// INT1 watchdog poll rate in shake-only mode (no FIFO cadence to track)
#define LSM6DSO_SHAKE_WDT_PERIOD_S 5U

// Consecutive stuck-high watchdog passes before a full stream recovery
#define LSM6DSO_SHAKE_STUCK_PASSES_MAX 3U

// Scale range for 16-bit two's complement samples
#define LSM6DSO_S16_SCALE_RANGE 32768

// FIFO tag identifying an accelerometer (XL) sample
#define LSM6DSO_FIFO_TAG_XL_NC 0x02U

// Maximum FIFO watermark (WTM[8:0] is 9 bits)
#define LSM6DSO_FIFO_WTM_MAX PBL_BIT_MASK(9)

// Registers
#define LSM6DSO_FIFO_CTRL1        0x07U
#define LSM6DSO_FIFO_CTRL2        0x08U
#define LSM6DSO_FIFO_CTRL3        0x09U
#define LSM6DSO_FIFO_CTRL4        0x0AU
#define LSM6DSO_INT1_CTRL         0x0DU
#define LSM6DSO_WHO_AM_I          0x0FU
#define LSM6DSO_CTRL1_XL          0x10U
#define LSM6DSO_CTRL3_C           0x12U
#define LSM6DSO_CTRL5_C           0x14U
#define LSM6DSO_CTRL9_XL          0x18U
#define LSM6DSO_ALL_INT_SRC       0x1AU
#define LSM6DSO_WAKE_UP_SRC       0x1BU
#define LSM6DSO_STATUS_REG        0x1EU
#define LSM6DSO_OUTX_L_A          0x28U
#define LSM6DSO_FIFO_STATUS1      0x3AU
#define LSM6DSO_FIFO_STATUS2      0x3BU
#define LSM6DSO_TAP_CFG0          0x56U
#define LSM6DSO_TAP_CFG2          0x58U
#define LSM6DSO_WAKE_UP_THS       0x5BU
#define LSM6DSO_WAKE_UP_DUR       0x5CU
#define LSM6DSO_MD1_CFG           0x5EU
#define LSM6DSO_FIFO_DATA_OUT_TAG 0x78U

// WHO_AM_I value
#define LSM6DSO_WHO_AM_I_VAL 0x6CU

// CTRL1_XL fields
#define LSM6DSO_CTRL1_XL_ODR_MASK  PBL_GENMASK(7, 4)
#define LSM6DSO_CTRL1_XL_ODR_OFF   0x0U
#define LSM6DSO_CTRL1_XL_ODR_12HZ5 0x1U
#define LSM6DSO_CTRL1_XL_ODR_26HZ  0x2U
#define LSM6DSO_CTRL1_XL_ODR_52HZ  0x3U
#define LSM6DSO_CTRL1_XL_ODR_104HZ 0x4U
#define LSM6DSO_CTRL1_XL_ODR_208HZ 0x5U
#define LSM6DSO_CTRL1_XL_FS_MASK   PBL_GENMASK(3, 2)
#define LSM6DSO_CTRL1_XL_FS_2G     0x0U
#define LSM6DSO_CTRL1_XL_FS_16G    0x1U
#define LSM6DSO_CTRL1_XL_FS_4G     0x2U
#define LSM6DSO_CTRL1_XL_FS_8G     0x3U

// CTRL3_C fields
#define LSM6DSO_CTRL3_C_SW_RESET PBL_BIT(0)
#define LSM6DSO_CTRL3_C_IF_INC   PBL_BIT(2)
#define LSM6DSO_CTRL3_C_BDU      PBL_BIT(6)

// CTRL5_C fields
#define LSM6DSO_CTRL5_C_XL_ULP_EN PBL_BIT(7)

// CTRL9_XL fields
#define LSM6DSO_CTRL9_XL_I3C_DISABLE PBL_BIT(1)

// INT1_CTRL fields
#define LSM6DSO_INT1_CTRL_DRDY_XL  PBL_BIT(0)
#define LSM6DSO_INT1_CTRL_FIFO_TH  PBL_BIT(3)
#define LSM6DSO_INT1_CTRL_FIFO_OVR PBL_BIT(4)

// WAKE_UP_SRC fields
#define LSM6DSO_WAKE_UP_SRC_WU_IA              PBL_BIT(3)
#define LSM6DSO_WAKE_UP_SRC_AXIS_WU(chip_axis) PBL_BIT(2U - (chip_axis))

// STATUS_REG fields
#define LSM6DSO_STATUS_REG_XLDA PBL_BIT(0)

// FIFO_CTRL2 fields
#define LSM6DSO_FIFO_CTRL2_WTM8 PBL_BIT(0)

// FIFO_CTRL3 fields
#define LSM6DSO_FIFO_CTRL3_BDR_XL_MASK  PBL_GENMASK(3, 0)
#define LSM6DSO_FIFO_CTRL3_BDR_XL_12HZ5 0x1U
#define LSM6DSO_FIFO_CTRL3_BDR_XL_26HZ  0x2U
#define LSM6DSO_FIFO_CTRL3_BDR_XL_52HZ  0x3U
#define LSM6DSO_FIFO_CTRL3_BDR_XL_104HZ 0x4U
#define LSM6DSO_FIFO_CTRL3_BDR_XL_208HZ 0x5U

// FIFO_CTRL4 fields
#define LSM6DSO_FIFO_CTRL4_MODE_MASK   PBL_GENMASK(2, 0)
#define LSM6DSO_FIFO_CTRL4_MODE_BYPASS 0x0U
#define LSM6DSO_FIFO_CTRL4_MODE_STREAM 0x6U

// FIFO_STATUS fields
#define LSM6DSO_FIFO_STATUS2_DIFF_HI_MASK PBL_GENMASK(1, 0)
#define LSM6DSO_FIFO_STATUS2_FIFO_OVR_IA  PBL_BIT(6)
#define LSM6DSO_FIFO_STATUS2_FIFO_WTM_IA  PBL_BIT(7)

// TAP_CFG0 fields (slope_fds left at 0 to select the slope filter for wake-up)
#define LSM6DSO_TAP_CFG0_LIR             PBL_BIT(0)
#define LSM6DSO_TAP_CFG0_INT_CLR_ON_READ PBL_BIT(6)

// TAP_CFG2 fields
#define LSM6DSO_TAP_CFG2_INTERRUPTS_ENABLE PBL_BIT(7)

// WAKE_UP_THS fields
#define LSM6DSO_WAKE_UP_THS_WK_THS_MASK PBL_GENMASK(5, 0)

// WAKE_UP_DUR fields
#define LSM6DSO_WAKE_UP_DUR_WAKE_DUR_MASK PBL_GENMASK(6, 5)

// MD1_CFG fields
#define LSM6DSO_MD1_CFG_INT1_WU PBL_BIT(5)

// Raw counts to um/s2 at a range in mg, 1 mg being 9806.65 um/s2 = 196133 / 20
#define LSM6DSO_UMS2_NUM(mg) (((mg) / 10) * 196133)
#define LSM6DSO_UMS2_DEN     (2 * LSM6DSO_S16_SCALE_RANGE)

#define LSM6DSO_MG_TO_MM_S2(mg) ((int32_t)(((mg) * 196133LL + 10000) / 20000))

#define LSM6DSO_CHAN(mod, offset, mg)                                                         \
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, mod, offset, PBL_SENSOR_FMT_S16_LE, LSM6DSO_UMS2_NUM(mg), \
                  LSM6DSO_UMS2_DEN, -6, 0)

// Channels of a sample, both in the output registers and past the tag of a FIFO word
#define LSM6DSO_CHANS(mg)                                                        \
  {LSM6DSO_CHAN(PBL_SENSOR_MOD_X, 0, mg), LSM6DSO_CHAN(PBL_SENSOR_MOD_Y, 2, mg), \
   LSM6DSO_CHAN(PBL_SENSOR_MOD_Z, 4, mg)}

#define LSM6DSO_RANGE_DEFAULT                           \
  ((CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG == 4000)    ? 1U \
   : (CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG == 8000)  ? 2U \
   : (CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG == 16000) ? 3U \
                                                   : 0U)

static_assert(CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG == 2000 ||
                  CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG == 4000 ||
                  CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG == 8000 ||
                  CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG == 16000,
              "scale of 2000, 4000, 8000 or 16000 mg");

// Ranges, ascending
static const uint16_t s_range_mg[] = {2000U, 4000U, 8000U, 16000U};
static const int32_t s_ranges_mm_s2[] = {
  LSM6DSO_MG_TO_MM_S2(2000), LSM6DSO_MG_TO_MM_S2(4000), LSM6DSO_MG_TO_MM_S2(8000),
  LSM6DSO_MG_TO_MM_S2(16000)
};
static const uint8_t s_range_fs[] = {
  LSM6DSO_CTRL1_XL_FS_2G, LSM6DSO_CTRL1_XL_FS_4G, LSM6DSO_CTRL1_XL_FS_8G, LSM6DSO_CTRL1_XL_FS_16G
};
static const struct pbl_sensor_chan s_chans[][3] = {
  LSM6DSO_CHANS(2000), LSM6DSO_CHANS(4000), LSM6DSO_CHANS(8000), LSM6DSO_CHANS(16000)
};

const struct pbl_sensor_chan pbl_lsm6dso_chans[3] =
    LSM6DSO_CHANS(CONFIG_SENSOR_IMU_LSM6DSO_SCALE_MG);

static const int32_t s_freqs_mhz[] = {12500, 26000, 52000, 104000, 208000};

// Nominal frequency of a sampling interval the part is set to
static int32_t prv_interval_mhz(uint32_t interval_us) {
  if (interval_us == 0U) {
    return 0;
  } else if (interval_us >= 80000UL) {
    return s_freqs_mhz[0];
  } else if (interval_us >= 38461UL) {
    return s_freqs_mhz[1];
  } else if (interval_us >= 19230UL) {
    return s_freqs_mhz[2];
  } else if (interval_us >= 9615UL) {
    return s_freqs_mhz[3];
  } else {
    return s_freqs_mhz[4];
  }
}

////////////////////////////////////////////////////////////////////////////////
// Private
////////////////////////////////////////////////////////////////////////////////

static bool prv_lsm6dso_write(uint8_t reg, const uint8_t *data, uint16_t len) {
  return pbl_i2c_burst_write(&s_dev->i2c, reg, data, len) == 0;
}

static bool prv_lsm6dso_read(uint8_t reg, uint8_t *data, uint16_t len) {
  return pbl_i2c_burst_read(&s_dev->i2c, reg, data, len) == 0;
}

static bool prv_lsm6dso_read_fifo(uint8_t *buf, uint16_t samples) {
  uint8_t reg = LSM6DSO_FIFO_DATA_OUT_TAG;
  struct pbl_i2c_msg msgs[] = {
    {.buf = &reg, .len = 1U, .flags = PBL_I2C_MSG_WRITE},
    {.buf = buf,
     .len = samples * LSM6DSO_FIFO_WORD_SIZE_BYTES,
     .flags = PBL_I2C_MSG_READ | PBL_I2C_MSG_DMA_SAFE},
  };

  // The level the INT1 interrupt was taken at is gone
  s_dev->state->int1_time_valid = false;

  return pbl_i2c_transfer(&s_dev->i2c, msgs, PBL_ARRAY_SIZE(msgs)) == 0;
}

static uint8_t prv_fs_bits(void) {
  return PBL_FIELD_PREP(LSM6DSO_CTRL1_XL_FS_MASK, s_range_fs[s_dev->state->range]);
}

//! Time of the last INT1 interrupt, if not used yet
static bool prv_take_int1_time(uint64_t *time_us) {
  struct pbl_lsm6dso_state *state = s_dev->state;
  bool valid;

  pbl_irq_lock();
  valid = state->int1_time_valid;
  *time_us = state->int1_time_us;
  state->int1_time_valid = false;
  pbl_irq_unlock();

  return valid;
}

static void prv_rate_reset(void) {
  pbl_sensor_rate_reset(&s_dev->state->rate, s_dev->state->sampling_interval_us);
  s_dev->state->rate_frames = 0U;
}

// Report the samples read into buf, a buffer from pbl_sensor_buf_alloc(). Kept free of device
// I/O so it can run after the I2C reads instead of in between them. The timestamp is timed when
// it comes from the INT1 interrupt.
static void prv_lsm6dso_process_samples(uint8_t *buf, uint16_t num_samples, uint64_t timestamp_us,
                                        bool timed) {
  struct pbl_lsm6dso_state *state = s_dev->state;

  state->rate_frames += num_samples;
  if (timed) {
    pbl_sensor_rate_update(&state->rate, timestamp_us, state->rate_frames);
    state->rate_frames = 0U;
  }

  // Each FIFO word is a tag byte followed by 6 data bytes; point the batch at the
  // first data byte and step over the tags with the stride.
  const struct pbl_sensor_batch batch = {
    .data = &buf[1],
    .chans = s_chans[state->range],
    .num_chans = PBL_ARRAY_SIZE(s_chans[0]),
    .stride = LSM6DSO_FIFO_WORD_SIZE_BYTES,
    .num_frames = num_samples,
    .timestamp_us = timestamp_us,
    .interval_us = state->rate.interval_us,
  };

  pbl_sensor_report(&s_dev->sensor, &batch);
}

//! Buffer for a FIFO read, or NULL if none is free
static uint8_t *prv_alloc_buf(void) {
  uint8_t *buf = pbl_sensor_buf_alloc(&s_dev->sensor, nullptr);

  if (buf == nullptr) {
    PBL_LOG_DBG("No free buffer, leaving samples in the FIFO");
  }

  return buf;
}

static uint8_t prv_get_bdr(uint32_t sampling_interval_us) {
  if (sampling_interval_us >= 80000UL) {
    return LSM6DSO_FIFO_CTRL3_BDR_XL_12HZ5;
  } else if (sampling_interval_us >= 38461UL) {
    return LSM6DSO_FIFO_CTRL3_BDR_XL_26HZ;
  } else if (sampling_interval_us >= 19230UL) {
    return LSM6DSO_FIFO_CTRL3_BDR_XL_52HZ;
  } else if (sampling_interval_us >= 9615UL) {
    return LSM6DSO_FIFO_CTRL3_BDR_XL_104HZ;
  } else {
    return LSM6DSO_FIFO_CTRL3_BDR_XL_208HZ;
  }
}

//! Stop and flush the FIFO
static bool prv_lsm6dso_bypass_fifo(void) {
  uint8_t val = PBL_FIELD_PREP(LSM6DSO_FIFO_CTRL4_MODE_MASK, LSM6DSO_FIFO_CTRL4_MODE_BYPASS);

  s_dev->state->drain_pending = false;
  s_dev->state->int1_time_valid = false;

  if (!prv_lsm6dso_write(LSM6DSO_FIFO_CTRL4, &val, 1)) {
    PBL_LOG_ERR("Could not write FIFO_CTRL4 register");
    return false;
  }

  return true;
}

static bool prv_lsm6dso_enable_fifo(uint16_t num_samples) {
  bool ret;
  uint8_t val;
  uint16_t wtm;

  ret = prv_lsm6dso_bypass_fifo();
  if (!ret) {
    return ret;
  }

  prv_rate_reset();

  // Watermark threshold WTM[8:0]: low 8 bits in FIFO_CTRL1, MSB in FIFO_CTRL2
  wtm = PBL_MIN(num_samples, LSM6DSO_FIFO_WTM_MAX);

  val = PBL_FIELD_GET(PBL_GENMASK(7, 0), wtm);
  ret = prv_lsm6dso_write(LSM6DSO_FIFO_CTRL1, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write FIFO_CTRL1 register");
    return ret;
  }

  val = PBL_FIELD_PREP(LSM6DSO_FIFO_CTRL2_WTM8, PBL_FIELD_GET(PBL_BIT(8), wtm));
  ret = prv_lsm6dso_write(LSM6DSO_FIFO_CTRL2, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write FIFO_CTRL2 register");
    return ret;
  }

  // Accelerometer batch data rate (gyro left not batched)
  val = PBL_FIELD_PREP(LSM6DSO_FIFO_CTRL3_BDR_XL_MASK,
                       prv_get_bdr(s_dev->state->sampling_interval_us));
  ret = prv_lsm6dso_write(LSM6DSO_FIFO_CTRL3, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write FIFO_CTRL3 register");
    return ret;
  }

  // Continuous (stream) mode
  val = PBL_FIELD_PREP(LSM6DSO_FIFO_CTRL4_MODE_MASK, LSM6DSO_FIFO_CTRL4_MODE_STREAM);
  ret = prv_lsm6dso_write(LSM6DSO_FIFO_CTRL4, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write FIFO_CTRL4 register");
    return ret;
  }

  PBL_LOG_DBG("FIFO enabled with threshold %" PRIu16, wtm);

  return true;
}

//! Time of the last sample just read, with @p left newer ones still in the FIFO
static uint64_t prv_last_frame_time(uint16_t left) {
  return pbl_uptime_us() - (uint64_t)left * s_dev->state->rate.interval_us;
}

//! Report the samples queued in the FIFO. Returns -ENOBUFS if it ran out of buffers with samples
//! left: the buf_ready operation goes on.
static int prv_lsm6dso_drain_fifo(void) {
  s_dev->state->drain_pending = false;

  for (unsigned int i = 0U; i < LSM6DSO_DRAIN_CHUNKS_MAX; i++) {
    uint8_t status[2];
    uint16_t queued;
    uint16_t samples;

    if (!prv_lsm6dso_read(LSM6DSO_FIFO_STATUS1, status, 2)) {
      PBL_LOG_ERR("Could not read FIFO_STATUS registers");
      return 0;
    }

    queued = (PBL_FIELD_GET(LSM6DSO_FIFO_STATUS2_DIFF_HI_MASK, status[1]) << 8U) | status[0];
    samples = PBL_MIN(queued, LSM6DSO_FIFO_SIZE);
    if (samples == 0U) {
      return 0;
    }

    uint8_t *buf = prv_alloc_buf();
    if (buf == nullptr) {
      s_dev->state->drain_pending = true;
      return -ENOBUFS;
    }

    if (!prv_lsm6dso_read_fifo(buf, samples)) {
      pbl_sensor_buf_free(&s_dev->sensor, buf);
      prv_rate_reset();
      PBL_LOG_ERR("Failed to read samples");
      return 0;
    }

    prv_lsm6dso_process_samples(buf, samples, prv_last_frame_time(queued - samples), false);
    s_dev->state->last_fifo_read_tick = pbl_uptime_ticks();
  }

  return 0;
}

static void prv_lsm6dso_recover(void);
static uint32_t prv_ms_since_last_fifo_read(void);

static void prv_lsm6dso_dispatch_shake(uint8_t wake_up_src, uint64_t timestamp_us) {
  uint8_t raw[LSM6DSO_SAMPLE_SIZE_BYTES] = {0U};
  enum pbl_sensor_mod mod = PBL_SENSOR_MOD_Z;
  int16_t val = 0;
  bool found = false;

  if (!prv_lsm6dso_read(LSM6DSO_OUTX_L_A, raw, sizeof(raw))) {
    PBL_LOG_ERR("Failed to read sample");
  }

  for (uint8_t a = 0U; a < 3U; a++) {
    int16_t v;

    if ((wake_up_src & LSM6DSO_WAKE_UP_SRC_AXIS_WU(a)) == 0U) {
      continue;
    }

    v = (int16_t)pbl_get_le16(&raw[a * 2U]);
    if (!found || PBL_ABS(v) > PBL_ABS(val)) {
      mod = (enum pbl_sensor_mod)(PBL_SENSOR_MOD_X + a);
      val = v;
      found = true;
    }
  }

  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = mod,
    .direction = (val < 0) ? -1 : 1,
    .timestamp_us = timestamp_us,
  };

  pbl_sensor_report_event(&s_dev->sensor, &event);
}

//! INT1 servicing pass kind, logged by the no-action diagnostic
enum int1_pass {
  INT1_PASS_INITIAL = 0,
  INT1_PASS_REQUEUE = 1,
  INT1_PASS_RETRY = 2,
};

//! Single INT1 servicing pass; returns true if any INT source was handled.
//! fifo_progress is set when FIFO data was consumed (samples or overrun).
static bool prv_lsm6dso_service_int1(enum int1_pass pass, bool *fifo_progress) {
  bool ret;
  uint8_t fifo_status[2] = {0U, 0U};
  uint8_t wake_up_src = 0U;
  bool action_taken = false;
  bool fifo_overrun = false;
  bool shake = false;
  uint16_t queued = 0U;
  uint16_t samples = 0U;
  uint64_t timestamp_us = 0U;
  uint64_t int1_time_us;
  bool int1_timed;
  bool timed = false;
  uint8_t *buf = nullptr;

  // The FIFO is left to the recovery waiting for a buffer
  if (s_dev->state->recovery_deferred) {
    return true;
  }

  int1_timed = prv_take_int1_time(&int1_time_us);

  // Read all device registers back-to-back to keep the I2C critical section
  // short, then convert/dispatch below. The sample processing has no dependency
  // on these reads, so deferring it avoids stretching the gap between the FIFO
  // read and the WAKE_UP_SRC read if this task gets preempted mid-handler.
  if (s_dev->state->fifo_on) {
    // WTM/OVR flags and DIFF must come from one burst read: a split read can
    // catch the FIFO counter mid-update and see WTM_IA set with DIFF reading 0
    ret = prv_lsm6dso_read(LSM6DSO_FIFO_STATUS1, fifo_status, 2);
    if (!ret) {
      PBL_LOG_ERR("Could not read FIFO_STATUS registers");
      return false;
    }

    if ((fifo_status[1] & LSM6DSO_FIFO_STATUS2_FIFO_OVR_IA) != 0U) {
      fifo_overrun = true;
    } else if ((fifo_status[1] & LSM6DSO_FIFO_STATUS2_FIFO_WTM_IA) != 0U) {
      queued =
          (PBL_FIELD_GET(LSM6DSO_FIFO_STATUS2_DIFF_HI_MASK, fifo_status[1]) << 8U) | fifo_status[0];
      samples = PBL_MIN(queued, LSM6DSO_FIFO_SIZE);

      if (samples > 0U) {
        buf = prv_alloc_buf();
        if (buf == nullptr) {
          // The samples stay queued; the class tells when a buffer is free
          return true;
        }

        if (!prv_lsm6dso_read_fifo(buf, samples)) {
          pbl_sensor_buf_free(&s_dev->sensor, buf);
          prv_rate_reset();
          PBL_LOG_ERR("Failed to read samples");
          return false;
        }

        // The interrupt fired as the level reached the watermark
        timed = int1_timed && samples >= s_dev->state->num_samples;
        if (timed) {
          timestamp_us = int1_time_us + (uint64_t)(samples - s_dev->state->num_samples) *
                                            s_dev->state->rate.interval_us;
        } else {
          timestamp_us = prv_last_frame_time(queued - samples);
        }
        s_dev->state->last_fifo_read_tick = pbl_uptime_ticks();
      }
    }
  }

  if (s_dev->state->shake_detection_enabled) {
    ret = prv_lsm6dso_read(LSM6DSO_WAKE_UP_SRC, &wake_up_src, 1);
    if (!ret) {
      PBL_LOG_ERR("Could not read WAKE_UP_SRC register");
      if (buf != nullptr) {
        pbl_sensor_buf_free(&s_dev->sensor, buf);
        prv_rate_reset();
      }
      return false;
    }

    shake = (wake_up_src & LSM6DSO_WAKE_UP_SRC_WU_IA) != 0U;
  }

  if (fifo_overrun) {
    PBL_LOG_WRN("FIFO overrun detected, recovering");
    prv_lsm6dso_recover();
    action_taken = true;
    *fifo_progress = true;
  } else if (samples > 0U) {
    prv_lsm6dso_process_samples(buf, samples, timestamp_us, timed);
    action_taken = true;
    *fifo_progress = true;
  }

  if (shake) {
    // WU_IA stays set while the wake-up condition persists (LIR), so only
    // dispatch on its assertion to avoid flooding events
    if (!s_dev->state->wu_active) {
      prv_lsm6dso_dispatch_shake(wake_up_src, int1_timed ? int1_time_us : pbl_uptime_us());
    }
    action_taken = true;
  }
  s_dev->state->wu_active = shake;

  if (!action_taken) {
    // Registers not read this pass (gated on num_samples/shake state) log as 0
    PBL_LOG_WRN("INT1 triggered but no action taken (FIFO_STATUS2 0x%02" PRIx8
                " WAKE_UP_SRC 0x%02" PRIx8 " num_samples %" PRIu16
                " shake_en %d pass %u"
                " last_read %" PRIu32 "ms ago)",
                fifo_status[1], wake_up_src, s_dev->state->num_samples,
                s_dev->state->shake_detection_enabled, (unsigned int)pass,
                prv_ms_since_last_fifo_read());
  }

  return action_taken;
}

static void prv_work_cb(void *data) {
  void (*work)(void) = data;

  pbl_sensor_lock(&s_dev->sensor);
  work();
  pbl_sensor_unlock(&s_dev->sensor);
}

//! Run driver work on the timer task, with the device lock held
static void prv_queue_work(void (*work)(void)) {
  pbl_sys_work_call_high(prv_work_cb, (void *)work);
}

static void prv_queue_work_from_isr(void (*work)(void)) {
  pbl_sys_work_call_high_from_isr(prv_work_cb, (void *)work);
}

static void prv_lsm6dso_int1_work_handler(void) {
  bool fifo_progress = false;
  // Best-effort pass tagging: an ISR enqueue racing a pending requeue gets
  // labeled as a requeue; diagnostic only
  enum int1_pass pass = s_dev->state->int1_requeued ? INT1_PASS_REQUEUE : INT1_PASS_INITIAL;
  bool action_taken;

  s_dev->state->int1_requeued = false;
  action_taken = prv_lsm6dso_service_int1(pass, &fifo_progress);

  // Sources asserting while the pad is high produce no new edge: requeue on
  // FIFO progress, recover when nothing was serviced (stuck pad). A pad held
  // by a persistent wake-up condition is left to the stall watchdog.
  if (!pbl_gpio_get(&s_dev->int1_in)) {
    return;
  }

  if (fifo_progress) {
    s_dev->state->int1_requeued = true;
    prv_queue_work(prv_lsm6dso_int1_work_handler);
    return;
  }

  if (action_taken) {
    return;
  }

  // A source asserting between the status reads and the pad re-check is
  // indistinguishable from a stuck pad, and recovering would discard it.
  // Retry the servicing pass once (a latched wake-up or a fresh FIFO
  // threshold is visible on re-read) and only recover if the pad is still
  // high with nothing serviced.
  action_taken = prv_lsm6dso_service_int1(INT1_PASS_RETRY, &fifo_progress);
  if (fifo_progress) {
    s_dev->state->int1_requeued = true;
    prv_queue_work(prv_lsm6dso_int1_work_handler);
  } else if (!action_taken && pbl_gpio_get(&s_dev->int1_in)) {
    prv_lsm6dso_recover();
  }
}

static void prv_lsm6dso_int1_irq_handler(void *arg) {
  s_dev->state->int1_time_us = pbl_uptime_us();
  s_dev->state->int1_time_valid = true;
  s_dev->state->num_int1_irqs++;
  // A rising edge proves the pad was low, i.e. the wake-up source deasserted
  s_dev->state->wu_active = false;
  // ... which also breaks any stuck-high streak the watchdog counted
  s_dev->state->shake_stuck_passes = 0U;
  prv_queue_work_from_isr(prv_lsm6dso_int1_work_handler);
}

static bool prv_configure_odr(uint32_t sampling_interval_us, bool shake_detection_enabled) {
  uint8_t odr;
  uint8_t val;
  bool ret;

  // If shake detection is enabled, ensure a minimum ODR of 12.5Hz (80ms)
  if (shake_detection_enabled && (sampling_interval_us == 0UL)) {
    sampling_interval_us = 80000UL;
  }

  if (sampling_interval_us == 0U) {
    odr = LSM6DSO_CTRL1_XL_ODR_OFF;
    sampling_interval_us = 0UL;
  } else if (sampling_interval_us >= 80000UL) {
    odr = LSM6DSO_CTRL1_XL_ODR_12HZ5;
    sampling_interval_us = 80000UL;
  } else if (sampling_interval_us >= 38461UL) {
    odr = LSM6DSO_CTRL1_XL_ODR_26HZ;
    sampling_interval_us = 38461UL;
  } else if (sampling_interval_us >= 19230UL) {
    odr = LSM6DSO_CTRL1_XL_ODR_52HZ;
    sampling_interval_us = 19230UL;
  } else if (sampling_interval_us >= 9615UL) {
    odr = LSM6DSO_CTRL1_XL_ODR_104HZ;
    sampling_interval_us = 9615UL;
  } else {
    odr = LSM6DSO_CTRL1_XL_ODR_208HZ;
    sampling_interval_us = 4807UL;
  }

  val = PBL_FIELD_PREP(LSM6DSO_CTRL1_XL_ODR_MASK, odr) | prv_fs_bits();

  PBL_LOG_DBG("Configuring ODR to %" PRIu32 " ms (%" PRIu32 " mHz)", sampling_interval_us / 1000UL,
              sampling_interval_us > 0UL ? 1000000000UL / sampling_interval_us : 0UL);

  ret = prv_lsm6dso_write(LSM6DSO_CTRL1_XL, &val, 1);
  if (!ret) {
    return ret;
  }

  // Allow the accelerometer to stabilize after an ODR/power-mode change
  if (odr != LSM6DSO_CTRL1_XL_ODR_OFF) {
    pbl_sleep_ms(10);
  }

  if (sampling_interval_us != s_dev->state->sampling_interval_us) {
    s_dev->state->sampling_interval_us = sampling_interval_us;
    prv_rate_reset();
  }

  return true;
}

static bool prv_configure_int1(bool shake_detection_enabled, bool fifo_enabled) {
  bool ret;
  uint8_t int1_ctrl;
  uint8_t md1_cfg;
  uint8_t tap_cfg2;

  int1_ctrl = 0U;
  md1_cfg = 0U;

  if (fifo_enabled) {
    int1_ctrl |= LSM6DSO_INT1_CTRL_FIFO_TH | LSM6DSO_INT1_CTRL_FIFO_OVR;
  }

  if (shake_detection_enabled) {
    md1_cfg |= LSM6DSO_MD1_CFG_INT1_WU;
  }

  ret = prv_lsm6dso_write(LSM6DSO_INT1_CTRL, &int1_ctrl, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write INT1_CTRL register");
    return ret;
  }

  PBL_LOG_DBG("INT1_CTRL configured: %02" PRIx8, int1_ctrl);

  // Basic interrupt functions must be enabled for the wake-up event routing
  tap_cfg2 = shake_detection_enabled ? LSM6DSO_TAP_CFG2_INTERRUPTS_ENABLE : 0U;
  ret = prv_lsm6dso_write(LSM6DSO_TAP_CFG2, &tap_cfg2, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write TAP_CFG2 register");
    return ret;
  }

  ret = prv_lsm6dso_write(LSM6DSO_MD1_CFG, &md1_cfg, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write MD1_CFG register");
    return ret;
  }

  PBL_LOG_DBG("MD1_CFG configured: %02" PRIx8, md1_cfg);

  return true;
}

static void prv_lsm6dso_recover_run(void) {
  uint8_t val;

  s_dev->state->recovery_deferred = false;
  prv_rate_reset();

  if (!prv_configure_int1(false, false)) {
    return;
  }

  // Salvage queued samples: the FIFO is not reset until a buffer took the last of them
  if (s_dev->state->fifo_on && prv_lsm6dso_drain_fifo() == -ENOBUFS) {
    s_dev->state->recovery_deferred = true;
    return;
  }

  // Clear any latched function INT source while routing is quiesced
  if (!prv_lsm6dso_read(LSM6DSO_ALL_INT_SRC, &val, 1)) {
    PBL_LOG_ERR("Could not read ALL_INT_SRC register");
    return;
  }

  if (val != 0U) {
    PBL_LOG_WRN("Discarded latched INT sources during recovery (ALL_INT_SRC 0x%02" PRIx8 ")", val);
  }

  if (!prv_configure_odr(s_dev->state->req_interval_us, s_dev->state->shake_detection_enabled)) {
    PBL_LOG_ERR("Could not configure ODR");
    return;
  }

  if (s_dev->state->fifo_on) {
    if (!prv_lsm6dso_enable_fifo(s_dev->state->num_samples)) {
      return;
    }
  }

  if (!prv_configure_int1(s_dev->state->shake_detection_enabled, s_dev->state->fifo_on)) {
    return;
  }

  s_dev->state->wu_active = false;
  s_dev->state->last_fifo_read_tick = pbl_uptime_ticks();
}

//! Recover a dead INT1/FIFO stream by re-asserting ODR, FIFO and INT routing.
//! Routing is quiesced first so a latched-high pad produces a fresh edge.
static void prv_lsm6dso_recover(void) {
  if (!s_dev->state->recovery_deferred) {
    s_dev->state->num_recoveries++;
    PBL_ANALYTICS_ADD(accel_stream_recovery_count, 1);
    PBL_LOG_WRN("Recovering accel stream (count %" PRIu32 ")", s_dev->state->num_recoveries);
  }

  prv_lsm6dso_recover_run();
}

static uint32_t prv_ms_since_last_fifo_read(void) {
  uint64_t ticks = pbl_uptime_ticks() - s_dev->state->last_fifo_read_tick;
  return (uint32_t)((ticks * 1000) / PBL_TICK_HZ);
}

static uint32_t prv_stall_threshold_ms(void) {
  return PBL_MAX(LSM6DSO_STALL_MARGIN * s_dev->state->int1_period_ms, LSM6DSO_STALL_MIN_MS);
}

//! Arm/disarm the INT1 stall watchdog to match the active INT1 sources.
//! Call after the FIFO or shake_detection_enabled changes.
static void prv_update_int1_watchdog(void) {
  pbl_wallclock_work_stop(&s_dev->state->int1_wdt_timer);
  s_dev->state->shake_stuck_passes = 0U;

  if (s_dev->state->fifo_on) {
    s_dev->state->last_fifo_read_tick = pbl_uptime_ticks();
    s_dev->state->int1_period_ms =
        (s_dev->state->sampling_interval_us * s_dev->state->num_samples) / 1000;
    pbl_wallclock_work_start(&pbl_sys_workq_high, &s_dev->state->int1_wdt_timer, 1,
                             PBL_MAX(PBL_DIV_ROUND_UP(s_dev->state->int1_period_ms, 1000UL), 1U));
  } else if (s_dev->state->shake_detection_enabled) {
    pbl_wallclock_work_start(&pbl_sys_workq_high, &s_dev->state->int1_wdt_timer, 1,
                             LSM6DSO_SHAKE_WDT_PERIOD_S);
  }
}

//! Shared by the INT1 watchdog and the peek staleness trigger;
//! re-validates the stall at execution time.
static void prv_stall_check_work_cb(void) {
  uint32_t ms_since_last_read;
  uint8_t fifo_status[2] = {0U, 0U};

  s_dev->state->recovery_pending = false;

  // Sampling may have stopped between scheduling and execution
  if (!s_dev->state->fifo_on) {
    // Shake-only mode: re-run the servicing pass if the pad is stuck high
    // (reading the INT source clears the latch); escalate to a full recovery
    // after consecutive passes that never release it.
    if (s_dev->state->shake_detection_enabled && pbl_gpio_get(&s_dev->int1_in)) {
      prv_lsm6dso_int1_work_handler();
      // A pad released by the pass is healthy; count only a still-high pad
      if (!pbl_gpio_get(&s_dev->int1_in)) {
        s_dev->state->shake_stuck_passes = 0U;
      } else if (++s_dev->state->shake_stuck_passes >= LSM6DSO_SHAKE_STUCK_PASSES_MAX) {
        PBL_LOG_WRN("INT1 pad stuck high for %" PRIu8 " shake watchdog passes, recovering",
                    s_dev->state->shake_stuck_passes);
        prv_lsm6dso_recover();
        s_dev->state->shake_stuck_passes = 0U;
      }
    } else {
      s_dev->state->shake_stuck_passes = 0U;
    }
    return;
  }

  ms_since_last_read = prv_ms_since_last_fifo_read();
  if (ms_since_last_read < prv_stall_threshold_ms()) {
    return;
  }

  // Tells a lost edge (pad high) from an IMU not raising INT1 (pad low)
  if (!prv_lsm6dso_read(LSM6DSO_FIFO_STATUS1, fifo_status, 2)) {
    PBL_LOG_ERR("Could not read FIFO_STATUS registers");
  }

  PBL_LOG_WRN("FIFO stream stalled for %" PRIu32 " ms (INT1 pad %d irqs %" PRIu32
              " FIFO_STATUS1 0x%02" PRIx8 " FIFO_STATUS2 0x%02" PRIx8 ")",
              ms_since_last_read, pbl_gpio_get(&s_dev->int1_in), s_dev->state->num_int1_irqs,
              fifo_status[0], fifo_status[1]);
  prv_lsm6dso_recover();
}

static void prv_int1_wdt_cb(struct pbl_work *work) {
  prv_queue_work(prv_stall_check_work_cb);
}

// Wake-up threshold steps of a 64th of the full scale, 1 mg being 196133/20000 mm/s2
#define LSM6DSO_WK_THS_STEP_DEN (64 * 20000)

static int64_t prv_wk_ths_step_num(uint8_t range) {
  return (int64_t)s_range_mg[range] * 196133;
}

static int32_t prv_wk_ths_mm_s2(uint8_t raw, uint8_t range) {
  return (int32_t)((raw * prv_wk_ths_step_num(range) + LSM6DSO_WK_THS_STEP_DEN / 2) /
                   LSM6DSO_WK_THS_STEP_DEN);
}

//! Program the wake-up threshold nearest to @p mm_s2 at a range
static int prv_write_wk_ths(int32_t mm_s2, uint8_t range) {
  const int64_t num = prv_wk_ths_step_num(range);
  const int64_t steps = ((int64_t)mm_s2 * LSM6DSO_WK_THS_STEP_DEN + num / 2) / num;
  const uint8_t raw = (uint8_t)PBL_MIN(steps, 63);
  const uint8_t val = PBL_FIELD_PREP(LSM6DSO_WAKE_UP_THS_WK_THS_MASK, raw);

  if (!prv_lsm6dso_write(LSM6DSO_WAKE_UP_THS, &val, 1)) {
    PBL_LOG_ERR("Could not write WAKE_UP_THS register");
    return -EIO;
  }

  s_dev->state->wk_ths_curr = raw;

  return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Sensor interface
////////////////////////////////////////////////////////////////////////////////

static int prv_init(const struct pbl_sensor *sensor) {
  bool ret;
  int err;
  uint8_t val;

  s_dev = PBL_CONTAINER_OF(sensor, const struct pbl_lsm6dso, sensor);
  s_dev->state->latency_us = PBL_SENSOR_LATENCY_NONE;
  s_dev->state->range = LSM6DSO_RANGE_DEFAULT;

  // Check device ID
  ret = prv_lsm6dso_read(LSM6DSO_WHO_AM_I, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not read WHO_AM_I register");
    return -ENODEV;
  }

  if (val != LSM6DSO_WHO_AM_I_VAL) {
    PBL_LOG_ERR("Unexpected id: 0x%02X!=0x%02X", val, LSM6DSO_WHO_AM_I_VAL);
    return -ENODEV;
  }

  // Perform a software reset (so we can rely on defaults)
  val = LSM6DSO_CTRL3_C_SW_RESET;
  ret = prv_lsm6dso_write(LSM6DSO_CTRL3_C, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL3_C register");
    return -EIO;
  }

  pbl_busy_wait_us(LSM6DSO_RESET_TIME_US);

  do {
    ret = prv_lsm6dso_read(LSM6DSO_CTRL3_C, &val, 1);
    if (!ret) {
      PBL_LOG_ERR("Could not read CTRL3_C register");
      return -EIO;
    }
  } while ((val & LSM6DSO_CTRL3_C_SW_RESET) != 0U);

  // Enable register auto-increment and block data update
  val = LSM6DSO_CTRL3_C_IF_INC | LSM6DSO_CTRL3_C_BDU;
  ret = prv_lsm6dso_write(LSM6DSO_CTRL3_C, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL3_C register");
    return -EIO;
  }

  // Disable I3C interface
  val = LSM6DSO_CTRL9_XL_I3C_DISABLE;
  ret = prv_lsm6dso_write(LSM6DSO_CTRL9_XL, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL9_XL register");
    return -EIO;
  }

  // Ultra-low-power mode (accelerometer still powered down here, as required to
  // toggle XL_ULP_EN). Gyroscope stays in power-down, so ULP is allowed.
  val = LSM6DSO_CTRL5_C_XL_ULP_EN;
  ret = prv_lsm6dso_write(LSM6DSO_CTRL5_C, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL5_C register");
    return -EIO;
  }

  // Configure scale (ODR off until sampling is requested)
  val = PBL_FIELD_PREP(LSM6DSO_CTRL1_XL_ODR_MASK, LSM6DSO_CTRL1_XL_ODR_OFF) | prv_fs_bits();
  ret = prv_lsm6dso_write(LSM6DSO_CTRL1_XL, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL1_XL register");
    return -EIO;
  }

  // Slope filter for wake-up, latch interrupts and clear them on read
  val = LSM6DSO_TAP_CFG0_LIR | LSM6DSO_TAP_CFG0_INT_CLR_ON_READ;
  ret = prv_lsm6dso_write(LSM6DSO_TAP_CFG0, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write TAP_CFG0 register");
    return -EIO;
  }

  // Configure wake-up threshold defaults
  val = PBL_FIELD_PREP(LSM6DSO_WAKE_UP_DUR_WAKE_DUR_MASK, CONFIG_SENSOR_IMU_LSM6DSO_WK_DUR_DEFAULT);
  ret = prv_lsm6dso_write(LSM6DSO_WAKE_UP_DUR, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write WAKE_UP_DUR register");
    return -EIO;
  }

  val = PBL_FIELD_PREP(LSM6DSO_WAKE_UP_THS_WK_THS_MASK, CONFIG_SENSOR_IMU_LSM6DSO_WK_THS_DEFAULT);
  ret = prv_lsm6dso_write(LSM6DSO_WAKE_UP_THS, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write WAKE_UP_THS register");
    return -EIO;
  }

  s_dev->state->wk_ths_curr = CONFIG_SENSOR_IMU_LSM6DSO_WK_THS_DEFAULT;
  s_dev->state->wk_ths_mm_s2 =
      prv_wk_ths_mm_s2(CONFIG_SENSOR_IMU_LSM6DSO_WK_THS_DEFAULT, LSM6DSO_RANGE_DEFAULT);

  err = pbl_intc_init(&s_dev->int1);
  if (err != 0) {
    PBL_LOG_ERR("INT1 interrupt controller unavailable");
    return err;
  }

  err = pbl_gpio_configure(&s_dev->int1_in, PBL_GPIO_INPUT);
  if (err != 0) {
    PBL_LOG_ERR("Could not configure the INT1 input (%d)", err);
    return err;
  }

  err = pbl_intc_request(&s_dev->int1, prv_lsm6dso_int1_irq_handler, nullptr);
  if (err != 0) {
    PBL_LOG_ERR("Could not request INT1 (%d)", err);
    return err;
  }

  err = pbl_intc_enable(&s_dev->int1);
  if (err != 0) {
    PBL_LOG_ERR("Could not enable INT1 (%d)", err);
    return err;
  }

  pbl_wallclock_work_init(&s_dev->state->int1_wdt_timer, prv_int1_wdt_cb);

  return 0;
}

static int prv_set_num_samples(uint32_t num_samples);

static uint16_t prv_latency_frames(void) {
  const struct pbl_lsm6dso_state *state = s_dev->state;

  return pbl_sensor_latency_to_frames(
      state->latency_us, (state->req_interval_us > 0U) ? state->sampling_interval_us : 0U,
      LSM6DSO_FIFO_THRESHOLD);
}

static int prv_set_sampling_interval(uint32_t interval_us, uint32_t *actual_us) {
  const bool was_streaming = s_dev->state->fifo_on;
  int ret;

  // Repeat calls must not reset the stall tracking
  if (interval_us != s_dev->state->req_interval_us) {
    uint16_t frames;

    // Report what was sampled at the old rate before changing it
    if (was_streaming) {
      prv_configure_int1(false, false);
      (void)prv_lsm6dso_drain_fifo();
    }

    s_dev->state->req_interval_us = interval_us;
    if (!prv_configure_odr(interval_us, s_dev->state->shake_detection_enabled)) {
      PBL_LOG_ERR("Could not configure ODR");
      return -EIO;
    }

    // The FIFO batches at the sampling rate, and only while sampling; its watermark keeps to
    // the report latency
    frames = prv_latency_frames();
    if (was_streaming || (interval_us > 0U && frames > 0U)) {
      ret = prv_set_num_samples(frames);
      if (ret != 0) {
        return ret;
      }
    } else {
      s_dev->state->num_samples = frames;
    }
  }

  *actual_us = (interval_us > 0U) ? s_dev->state->sampling_interval_us : 0U;

  PBL_LOG_DBG("Set sampling interval to %" PRIu32 " us", *actual_us);

  return 0;
}

static int prv_set_num_samples(uint32_t num_samples) {
  bool stream;
  bool ret;

  // Limit to FIFO threshold
  if (num_samples > LSM6DSO_FIFO_THRESHOLD) {
    num_samples = LSM6DSO_FIFO_THRESHOLD;
  }

  // Disable all INT1 before changing FIFO threshold
  prv_configure_int1(false, false);

  // Config change invalidates any queued stall check; re-arm the peek trigger
  s_dev->state->recovery_pending = false;
  s_dev->state->recovery_deferred = false;

  // Salvage queued samples
  if (s_dev->state->fifo_on) {
    (void)prv_lsm6dso_drain_fifo();
  }

  // Nothing to batch until a sampling frequency is set
  stream = num_samples > 0U && s_dev->state->req_interval_us > 0U;
  s_dev->state->num_samples = num_samples;
  s_dev->state->fifo_on = false;

  if (!stream) {
    (void)prv_lsm6dso_bypass_fifo();
  } else {
    // Configure FIFO in continuous mode with threshold
    ret = prv_lsm6dso_enable_fifo((uint16_t)num_samples);
    if (!ret) {
      PBL_LOG_ERR("Could not enable FIFO");
      return -EIO;
    }
    s_dev->state->fifo_on = true;
  }

  // Re-configure INT1
  ret = prv_configure_int1(s_dev->state->shake_detection_enabled, stream);
  if (!ret) {
    PBL_LOG_ERR("Could not configure INT1");
    return -EIO;
  }

  // Arm/disarm the INT1 liveness watchdog for the new source configuration
  prv_update_int1_watchdog();

  PBL_LOG_DBG("Set number of samples to %" PRIu32, num_samples);

  return 0;
}

//! True once a sample is ready, or when the status read fails.
static bool prv_data_ready(bool *read_ok) {
  uint8_t status;
  *read_ok = prv_lsm6dso_read(LSM6DSO_STATUS_REG, &status, 1);
  return !*read_ok || (status & LSM6DSO_STATUS_REG_XLDA) != 0U;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  int err = 0;
  bool ret;
  uint8_t ctrl1;
  uint8_t ctrl1_bck;
  uint8_t *raw = frame->data;

  frame->chans = s_chans[s_dev->state->range];
  frame->num_chans = PBL_ARRAY_SIZE(s_chans[0]);

  // If sampling is active, the FIFO batches samples for subscribers, so the
  // cached sample can be a full watermark period old. Read the output
  // registers instead: they update at ODR independently of the FIFO.
  if (s_dev->state->fifo_on) {
    // Self-heal: a stalled stream would otherwise freeze peek data forever
    if (!s_dev->state->recovery_pending &&
        (prv_ms_since_last_fifo_read() >= prv_stall_threshold_ms())) {
      s_dev->state->recovery_pending = true;
      prv_queue_work(prv_stall_check_work_cb);
    }

    ret = prv_lsm6dso_read(LSM6DSO_OUTX_L_A, raw, LSM6DSO_SAMPLE_SIZE_BYTES);
    if (!ret) {
      PBL_LOG_ERR("Failed to read sample");
      return -EIO;
    }

    frame->timestamp_us = pbl_uptime_us();

    return 0;
  }

  // Save CTRL1_XL
  ret = prv_lsm6dso_read(LSM6DSO_CTRL1_XL, &ctrl1_bck, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not read CTRL1_XL register");
    return -EIO;
  }

  // Enable continuous conversion at 52Hz to obtain a single measurement
  ctrl1 = PBL_FIELD_PREP(LSM6DSO_CTRL1_XL_ODR_MASK, LSM6DSO_CTRL1_XL_ODR_52HZ) | prv_fs_bits();
  ret = prv_lsm6dso_write(LSM6DSO_CTRL1_XL, &ctrl1, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL1_XL register");
    return -EIO;
  }

  // Poll for data ready (timeout after 100ms, ~5x the expected 20ms at 52Hz ODR)
  bool read_ok;
  int rc = PBL_POLL_SLEEP_MS(prv_data_ready(&read_ok), LSM6DSO_DRDY_POLL_DELAY_MS,
                             LSM6DSO_DRDY_POLL_TIMEOUT_MS);
  if (!read_ok) {
    PBL_LOG_ERR("Could not read STATUS_REG register");
    err = -EIO;
    goto end;
  }
  if (rc < 0) {
    PBL_LOG_ERR("DRDY timeout after %d ms", LSM6DSO_DRDY_POLL_TIMEOUT_MS);
    err = -EIO;
    goto end;
  }

  // Read sample
  ret = prv_lsm6dso_read(LSM6DSO_OUTX_L_A, raw, LSM6DSO_SAMPLE_SIZE_BYTES);
  if (!ret) {
    PBL_LOG_ERR("Failed to read sample");
    err = -EIO;
    goto end;
  }

  frame->timestamp_us = pbl_uptime_us();

end:
  // Restore CTRL1_XL (back to previous state, e.g. power-down or shake ODR)
  (void)prv_lsm6dso_write(LSM6DSO_CTRL1_XL, &ctrl1_bck, 1);

  return err;
}

static int prv_set_shake_detection(bool on) {
  bool ret;

  // Configure ODR (the requested interval, raised to 12.5Hz while detecting)
  ret = prv_configure_odr(s_dev->state->req_interval_us, on);
  if (!ret) {
    PBL_LOG_ERR("Could not configure ODR");
    return -EIO;
  }

  if (on) {
    uint8_t val;

    // WU_IA may be latched from a previous enablement or an ODR startup
    // transient; clear it so a phantom shake is not dispatched on enable
    if (!prv_lsm6dso_read(LSM6DSO_ALL_INT_SRC, &val, 1)) {
      PBL_LOG_ERR("Could not read ALL_INT_SRC register");
    }
  }

  // Configure INT1
  ret = prv_configure_int1(on, s_dev->state->fifo_on);
  if (!ret) {
    PBL_LOG_ERR("Could not configure INT1");
    return -EIO;
  }

  s_dev->state->shake_detection_enabled = on;
  s_dev->state->wu_active = false;
  // Arm/disarm the INT1 liveness watchdog now that shake routing changed
  prv_update_int1_watchdog();

  PBL_LOG_DBG("%s shake detection", on ? "Enabled" : "Disabled");

  return 0;
}

static int prv_set_shake_threshold(int32_t *mm_s2) {
  struct pbl_lsm6dso_state *state = s_dev->state;
  const int32_t req = PBL_MAX(*mm_s2, 0);
  int ret;

  ret = prv_write_wk_ths(req, state->range);
  if (ret != 0) {
    return ret;
  }

  state->wk_ths_mm_s2 = req;
  *mm_s2 = prv_wk_ths_mm_s2(state->wk_ths_curr, state->range);

  PBL_LOG_DBG("Configured shake threshold to %" PRId32 " mm/s2 (%" PRIu8 ")", *mm_s2,
              state->wk_ths_curr);

  return 0;
}

static int32_t prv_applied_latency(void) {
  const struct pbl_lsm6dso_state *state = s_dev->state;

  // Nothing is applied until a sampling frequency is set
  if (state->latency_us < 0 || state->req_interval_us == 0U) {
    return state->latency_us;
  }

  return (int32_t)(state->num_samples * state->sampling_interval_us);
}

static int prv_set_latency(int32_t *latency_us) {
  struct pbl_lsm6dso_state *state = s_dev->state;
  uint16_t frames;
  bool stream;
  int ret;

  state->latency_us = (*latency_us < 0) ? PBL_SENSOR_LATENCY_NONE : *latency_us;
  frames = prv_latency_frames();
  stream = frames > 0U && state->req_interval_us > 0U;

  if (frames != state->num_samples || stream != state->fifo_on) {
    ret = prv_set_num_samples(frames);
    if (ret != 0) {
      return ret;
    }
  }

  *latency_us = prv_applied_latency();

  return 0;
}

static int prv_set_range(int32_t *mm_s2) {
  struct pbl_lsm6dso_state *state = s_dev->state;
  const bool was_streaming = state->fifo_on;
  const uint8_t old = state->range;
  uint8_t range = 0U;
  int ret;

  while (range < PBL_ARRAY_SIZE(s_ranges_mm_s2) - 1U && s_ranges_mm_s2[range] < *mm_s2) {
    range++;
  }

  if (range != old) {
    // Report what was measured at the old range, and queue no more of it
    if (was_streaming) {
      prv_configure_int1(false, false);
      (void)prv_lsm6dso_drain_fifo();
      if (!prv_lsm6dso_bypass_fifo()) {
        return -EIO;
      }
    }

    // The threshold register is rewritten on the side keeping it from dropping in between
    if (range < old) {
      ret = prv_write_wk_ths(state->wk_ths_mm_s2, range);
      if (ret != 0) {
        return ret;
      }
    }

    state->range = range;
    if (!prv_configure_odr(state->req_interval_us, state->shake_detection_enabled)) {
      PBL_LOG_ERR("Could not configure range");
      state->range = old;
      return -EIO;
    }

    if (range > old) {
      ret = prv_write_wk_ths(state->wk_ths_mm_s2, range);
      if (ret != 0) {
        return ret;
      }
    }

    if (was_streaming) {
      ret = prv_set_num_samples(state->num_samples);
      if (ret != 0) {
        return ret;
      }
    }

    PBL_LOG_DBG("Set range to %" PRIu16 " mg", s_range_mg[range]);
  }

  *mm_s2 = s_ranges_mm_s2[state->range];

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                        enum pbl_sensor_attr attr, int32_t *val) {
  uint32_t actual_us;
  int ret;

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (*val < 0) {
        return -EINVAL;
      }
      ret = prv_set_sampling_interval(pbl_sensor_mhz_to_us(*val), &actual_us);
      if (ret == 0) {
        *val = prv_interval_mhz(actual_us);
      }
      return ret;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      return prv_set_latency(val);
    case PBL_SENSOR_ATTR_RANGE:
      return prv_set_range(val);
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = (s_dev->state->req_interval_us > 0U)
                 ? prv_interval_mhz(s_dev->state->sampling_interval_us)
                 : 0;
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = prv_applied_latency();
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = LSM6DSO_FIFO_SIZE;
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
      *val = s_ranges_mm_s2[s_dev->state->range];
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *avail = (struct pbl_sensor_attr_avail){
        .kind = PBL_SENSOR_AVAIL_LIST,
        .num = PBL_ARRAY_SIZE(s_freqs_mhz),
        .vals = s_freqs_mhz,
      };
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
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

static int prv_flush(const struct pbl_sensor *sensor) {
  if (s_dev->state->fifo_on) {
    (void)prv_lsm6dso_drain_fifo();
  }

  return 0;
}

static int prv_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  if (type != PBL_SENSOR_EVENT_SHAKE) {
    return -ENOTSUP;
  }

  return prv_set_shake_detection(on);
}

static int prv_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  return prv_set_shake_threshold(val);
}

static int prv_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  *val = prv_wk_ths_mm_s2(s_dev->state->wk_ths_curr, s_dev->state->range);

  return 0;
}

static void prv_buf_ready(const struct pbl_sensor *sensor) {
  if (s_dev->state->recovery_deferred) {
    prv_lsm6dso_recover_run();
    return;
  }

  if (s_dev->state->drain_pending && s_dev->state->fifo_on) {
    (void)prv_lsm6dso_drain_fifo();
  }

  if (pbl_gpio_get(&s_dev->int1_in)) {
    prv_lsm6dso_int1_work_handler();
  }
}

const struct pbl_sensor_ops pbl_lsm6dso_ops = {
  .init = prv_init,
  .read = prv_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .set_event = prv_set_event,
  .event_attr_set = prv_event_attr_set,
  .event_attr_get = prv_event_attr_get,
  .attr_get_avail = prv_attr_get_avail,
  .flush = prv_flush,
  .buf_ready = prv_buf_ready,
};

#include PBL_DT_INSTANCES(st_lsm6dso)
