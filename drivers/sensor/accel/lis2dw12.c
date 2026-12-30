/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/analytics/analytics.h>
#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/sensor/accel/lis2dw12.h>
#include <pbl/drivers/sensor/driver.h>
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

PBL_LOG_MODULE_DEFINE(driver_accel_lis2dw12, CONFIG_DRIVER_SENSOR_ACCEL_LOG_LEVEL);

// The single instance, for interrupt and timer contexts
static const struct pbl_lis2dw12 *s_dev;

// Implementation notes:
//
// - Peeking returns the last FIFO sample when sampling is active, otherwise
//   single-shot mode is used to perform the measurement
// - Low-power mode 1 (12-bit) is always used (minimum power mode)
// - Frames are reported in the sensor axes; the class applies the mount matrix.
// - ODR is limited to the [12.5, 200] Hz range
// - Shake detection uses 12.5Hz when no active sampling is ongoing
// - Wake-up duration absolute time depends on the ODR, a parameter that can
//   be changed depending on the sampling interval configuration. Value is NOT
//   adjusted automatically when ODR changes (we just have 2 bits...), so it is
//   possible to notice sensitivity changes when changing sampling interval.
// - INT1 mixes level (FIFO threshold) and latched (wake-up) sources on a
//   rising-edge interrupt, so a pad latched HIGH yields no further edges: shake
//   events die and the pending interrupt blocks deep sleep. The work handler
//   re-checks the pad after servicing; a watchdog recovers the stream (FIFO
//   cadence while sampling, fixed-rate pad poll in shake-only mode).

// Time to wait after reset (us)
#define LIS2DW12_RESET_TIME_US 5

// DRDY polling parameters for single-shot peeks
#define LIS2DW12_DRDY_POLL_DELAY_MS   (5)   /* ms between data-ready polls */
#define LIS2DW12_DRDY_POLL_TIMEOUT_MS (100) /* max wait (~5x 20ms at 50Hz ODR) */

// FIFO threshold periods without a FIFO read before the stream is considered
// stalled (>1x to tolerate scheduling jitter), and threshold lower bound
#define LIS2DW12_STALL_MARGIN 2U
#define LIS2DW12_STALL_MIN_MS 1000U

// INT1 watchdog poll rate in shake-only mode (no FIFO cadence to track)
#define LIS2DW12_SHAKE_WDT_PERIOD_S 5U

// Consecutive stuck-high watchdog passes before a full stream recovery
#define LIS2DW12_SHAKE_STUCK_PASSES_MAX 3U

// Scale range when in 12-bit mode (low-power mode 1)
#define LIS2DW12_S12_SCALE_RANGE PBL_BIT(11)

// I2C address bit set by the SA0 pin
#define LIS2DW12_ADDR_SA0 PBL_BIT(0)

// Registers
#define LIS2DW12_WHO_AM_I            0x0FU
#define LIS2DW12_UNDOC               0x17U
#define LIS2DW12_CTRL1               0x20U
#define LIS2DW12_CTRL2               0x21U
#define LIS2DW12_CTRL3               0x22U
#define LIS2DW12_CTRL4_INT1_PAD_CTRL 0x23U
#define LIS2DW12_CTRL5_INT2_PAD_CTRL 0x24U
#define LIS2DW12_CTRL6               0x25U
#define LIS2DW12_STATUS              0x27U
#define LIS2DW12_OUT_X_L             0x28U
#define LIS2DW12_FIFO_CTRL           0x2EU
#define LIS2DW12_FIFO_SAMPLES        0x2FU
#define LIS2DW12_WAKE_UP_THS         0x34U
#define LIS2DW12_WAKE_UP_DUR         0x35U
#define LIS2DW12_WAKE_UP_SRC         0x38U
#define LIS2DW12_ALL_INT_SRC         0x3BU
#define LIS2DW12_CTRL7               0x3FU

// WHO_AM_I fields
#define LIS2DW12_WHO_AM_I_VAL 0x44U

// UNDOC fields
#define LIS2DW12_UNDOC_ADDR_PULLUP_DIS PBL_BIT(6)

// CTRL1 fields
#define LIS2DW12_CTRL1_LP_MODE_MASK      PBL_GENMASK(1, 0)
#define LIS2DW12_CTRL1_LP_MODE1          0x0U
#define LIS2DW12_CTRL1_MODE_MASK         PBL_GENMASK(3, 2)
#define LIS2DW12_CTRL1_MODE_LP           0x0U
#define LIS2DW12_CTRL1_MODE_SINGLE       0x2U
#define LIS2DW12_CTRL1_ODR_MASK          PBL_GENMASK(7, 4)
#define LIS2DW12_CTRL1_ODR_PD            0x0U
#define LIS2DW12_CTRL1_ODR_1HZ6_LP_ONLY  0x1U
#define LIS2DW12_CTRL1_ODR_12HZ5         0x2U
#define LIS2DW12_CTRL1_ODR_25HZ          0x3U
#define LIS2DW12_CTRL1_ODR_50HZ          0x4U
#define LIS2DW12_CTRL1_ODR_100HZ         0x5U
#define LIS2DW12_CTRL1_ODR_200HZ         0x6U
#define LIS2DW12_CTRL1_ODR_400HZ_HP_ONLY 0x7U
#define LIS2DW12_CTRL1_ODR_800HZ_HP_ONLY 0x8U
#define LIS2DW12_CTRL1_ODR_1K6HZ_HP_ONLY 0x9U

// CTRL2 fields
#define LIS2DW12_CTRL2_SOFT_RESET PBL_BIT(6)
#define LIS2DW12_CTRL2_BOOT       PBL_BIT(7)

// CTRL3 fields
#define LIS2DW12_CTRL3_SLP_MODE_1              PBL_BIT(0)
#define LIS2DW12_CTRL3_SLP_MODE_SEL_SLP_MODE_1 PBL_BIT(1)
#define LIS2DW12_CTRL3_LIR                     PBL_BIT(4)

// CTRL4_INT1_PAD_CTRL fields
#define LIS2DW12_CTRL4_INT1_PAD_CTRL_INT1_WU  PBL_BIT(5)
#define LIS2DW12_CTRL4_INT1_PAD_CTRL_INT1_FTH PBL_BIT(1)

// CTRL5_INT2_PAD_CTRL fields
#define LIS2DW12_CTRL5_INT2_PAD_CTRL_INT2_OVR PBL_BIT(3)

// CTRL6 fields
#define LIS2DW12_CTRL6_FS_MASK PBL_GENMASK(5, 4)
#define LIS2DW12_CTRL6_FS_2G   0x0U
#define LIS2DW12_CTRL6_FS_4G   0x1U
#define LIS2DW12_CTRL6_FS_8G   0x2U
#define LIS2DW12_CTRL6_FS_16G  0x3U

// STATUS fields
#define LIS2DW12_STATUS_DRDY PBL_BIT(0)

// FIFO_CTRL fields
#define LIS2DW12_FIFO_CTRL_FTH_MASK         PBL_GENMASK(4, 0)
#define LIS2DW12_FIFO_CTRL_FIFO_MODE_MASK   PBL_GENMASK(7, 5)
#define LIS2DW12_FIFO_CTRL_FIFO_MODE_BYPASS 0x0U
#define LIS2DW12_FIFO_CTRL_FIFO_MODE_FIFO   0x1U
#define LIS2DW12_FIFO_CTRL_FIFO_MODE_CONT   0x6U

// FIFO_SAMPLES fields
#define LIS2DW12_FIFO_SAMPLES_DIFF_MASK PBL_GENMASK(5, 0)
#define LIS2DW12_FIFO_SAMPLES_FIFO_OVR  PBL_BIT(6)
#define LIS2DW12_FIFO_SAMPLES_FIFO_FTH  PBL_BIT(7)

// WAKE_UP_THS fields
#define LIS2DW12_WAKE_UP_THS_WK_THS_MASK PBL_GENMASK(5, 0)

// WAKE_UP_DUR fields
#define LIS2DW12_WAKE_UP_DUR_WAKE_DUR_MASK PBL_GENMASK(6, 5)

// WAKE_UP_SRC fields
#define LIS2DW12_WAKE_UP_SRC_WU_IA              PBL_BIT(3)
#define LIS2DW12_WAKE_UP_SRC_AXIS_WU(chip_axis) PBL_BIT(2U - (chip_axis))

// CTRL7 fields
#define LIS2DW12_CTRL7_INTERRUPTS_ENABLE PBL_BIT(5)
#define LIS2DW12_CTRL7_INT2_ON_INT1      PBL_BIT(6)

// Samples are 12-bit left-justified within a 16-bit little-endian word, so the raw word is the
// 12-bit value << 4: raw words to um/s2 at a range in mg, 1 mg being 9806.65 um/s2 = 196133 / 20
#define LIS2DW12_UMS2_NUM(mg) (((mg) / 10) * 196133)
#define LIS2DW12_UMS2_DEN     (2 * (LIS2DW12_S12_SCALE_RANGE << 4U))

#define LIS2DW12_MG_TO_MM_S2(mg) ((int32_t)(((mg) * 196133LL + 10000) / 20000))

#define LIS2DW12_CHAN(mod, offset, mg)                                                         \
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, mod, offset, PBL_SENSOR_FMT_S16_LE, LIS2DW12_UMS2_NUM(mg), \
                  LIS2DW12_UMS2_DEN, -6, 0)

#define LIS2DW12_CHANS(mg)                                                         \
  {LIS2DW12_CHAN(PBL_SENSOR_MOD_X, 0, mg), LIS2DW12_CHAN(PBL_SENSOR_MOD_Y, 2, mg), \
   LIS2DW12_CHAN(PBL_SENSOR_MOD_Z, 4, mg)}

#define LIS2DW12_RANGE_DEFAULT                             \
  ((CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG == 4000)    ? 1U \
   : (CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG == 8000)  ? 2U \
   : (CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG == 16000) ? 3U \
                                                      : 0U)

static_assert(CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG == 2000 ||
                  CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG == 4000 ||
                  CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG == 8000 ||
                  CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG == 16000,
              "scale of 2000, 4000, 8000 or 16000 mg");

// Ranges, ascending
static const uint16_t s_range_mg[] = {2000U, 4000U, 8000U, 16000U};
static const int32_t s_ranges_mm_s2[] = {
  LIS2DW12_MG_TO_MM_S2(2000), LIS2DW12_MG_TO_MM_S2(4000), LIS2DW12_MG_TO_MM_S2(8000),
  LIS2DW12_MG_TO_MM_S2(16000)
};
static const uint8_t s_range_fs[] = {
  LIS2DW12_CTRL6_FS_2G, LIS2DW12_CTRL6_FS_4G, LIS2DW12_CTRL6_FS_8G, LIS2DW12_CTRL6_FS_16G
};
static const struct pbl_sensor_chan s_chans[][3] = {
  LIS2DW12_CHANS(2000), LIS2DW12_CHANS(4000), LIS2DW12_CHANS(8000), LIS2DW12_CHANS(16000)
};

const struct pbl_sensor_chan pbl_lis2dw12_chans[3] =
    LIS2DW12_CHANS(CONFIG_SENSOR_ACCEL_LIS2DW12_SCALE_MG);

// Sampling frequencies in millihertz, ascending
static const int32_t s_freqs_mhz[] = {12500, 25000, 50000, 100000, 200000};

////////////////////////////////////////////////////////////////////////////////
// Private
////////////////////////////////////////////////////////////////////////////////

static bool prv_lis2dw12_write(uint8_t reg, const uint8_t *data, uint16_t len) {
  return pbl_i2c_burst_write(&s_dev->i2c, reg, data, len) == 0;
}

static bool prv_lis2dw12_read(uint8_t reg, uint8_t *data, uint16_t len) {
  return pbl_i2c_burst_read(&s_dev->i2c, reg, data, len) == 0;
}

static bool prv_lis2dw12_read_fifo(uint8_t *buf, uint8_t samples) {
  uint8_t reg = LIS2DW12_OUT_X_L;
  struct pbl_i2c_msg msgs[] = {
    {.buf = &reg, .len = 1U, .flags = PBL_I2C_MSG_WRITE},
    {.buf = buf,
     .len = samples * LIS2DW12_SAMPLE_SIZE_BYTES,
     .flags = PBL_I2C_MSG_READ | PBL_I2C_MSG_DMA_SAFE},
  };

  // The level the INT1 interrupt was taken at is gone
  s_dev->state->int1_time_valid = false;

  return pbl_i2c_transfer(&s_dev->i2c, msgs, PBL_ARRAY_SIZE(msgs)) == 0;
}

//! Time of the last INT1 interrupt, if not used yet
static bool prv_take_int1_time(uint64_t *time_us) {
  struct pbl_lis2dw12_state *state = s_dev->state;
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
static void prv_lis2dw12_process_samples(uint8_t *buf, uint8_t num_samples, uint64_t timestamp_us,
                                         bool timed) {
  struct pbl_lis2dw12_state *state = s_dev->state;

  state->rate_frames += num_samples;
  if (timed) {
    pbl_sensor_rate_update(&state->rate, timestamp_us, state->rate_frames);
    state->rate_frames = 0U;
  }

  // Keep the most recent sample around for reads.
  memcpy(state->last_sample, &buf[(num_samples - 1U) * LIS2DW12_SAMPLE_SIZE_BYTES],
         LIS2DW12_SAMPLE_SIZE_BYTES);
  state->last_sample_timestamp_us = timestamp_us;
  state->last_sample_valid = true;

  const struct pbl_sensor_batch batch = {
    .data = buf,
    .chans = s_chans[state->range],
    .num_chans = PBL_ARRAY_SIZE(s_chans[0]),
    .stride = LIS2DW12_SAMPLE_SIZE_BYTES,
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

//! Stop and flush the FIFO
static bool prv_lis2dw12_bypass_fifo(void) {
  uint8_t val =
      PBL_FIELD_PREP(LIS2DW12_FIFO_CTRL_FIFO_MODE_MASK, LIS2DW12_FIFO_CTRL_FIFO_MODE_BYPASS);

  s_dev->state->drain_pending = false;
  s_dev->state->int1_time_valid = false;

  if (!prv_lis2dw12_write(LIS2DW12_FIFO_CTRL, &val, 1)) {
    PBL_LOG_ERR("Could not write FIFO_CTRL register");
    return false;
  }

  return true;
}

static bool prv_lis2dw12_enable_fifo(uint8_t num_samples) {
  bool ret;
  uint8_t val;

  ret = prv_lis2dw12_bypass_fifo();
  if (!ret) {
    return ret;
  }

  prv_rate_reset();

  val = PBL_FIELD_PREP(LIS2DW12_FIFO_CTRL_FTH_MASK, num_samples) |
        PBL_FIELD_PREP(LIS2DW12_FIFO_CTRL_FIFO_MODE_MASK, LIS2DW12_FIFO_CTRL_FIFO_MODE_CONT);
  ret = prv_lis2dw12_write(LIS2DW12_FIFO_CTRL, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write FIFO_CTRL register");
    return ret;
  }

  PBL_LOG_DBG("FIFO enabled with threshold %" PRIu8, num_samples);

  return true;
}

//! Report the samples queued in the FIFO. Returns -ENOBUFS if no buffer was free for them: the
//! buf_ready operation goes on.
static int prv_lis2dw12_drain_fifo(void) {
  uint8_t val;
  uint8_t samples;

  s_dev->state->drain_pending = false;

  if (!prv_lis2dw12_read(LIS2DW12_FIFO_SAMPLES, &val, 1)) {
    PBL_LOG_ERR("Could not read FIFO_SAMPLES register");
    return 0;
  }

  samples = PBL_MIN(PBL_FIELD_GET(LIS2DW12_FIFO_SAMPLES_DIFF_MASK, val), LIS2DW12_FIFO_SIZE);
  if (samples == 0U) {
    return 0;
  }

  uint8_t *buf = prv_alloc_buf();
  if (buf == nullptr) {
    s_dev->state->drain_pending = true;
    return -ENOBUFS;
  }

  if (!prv_lis2dw12_read_fifo(buf, samples)) {
    pbl_sensor_buf_free(&s_dev->sensor, buf);
    prv_rate_reset();
    PBL_LOG_ERR("Failed to read samples");
    return 0;
  }

  prv_lis2dw12_process_samples(buf, samples, pbl_uptime_us(), false);
  s_dev->state->last_fifo_read_tick = pbl_uptime_ticks();

  return 0;
}

static void prv_lis2dw12_dispatch_shake(uint8_t wake_up_src, uint64_t timestamp_us) {
  uint8_t raw[LIS2DW12_SAMPLE_SIZE_BYTES] = {0U};
  enum pbl_sensor_mod mod = PBL_SENSOR_MOD_Z;
  int16_t val = 0;
  bool found = false;

  if (s_dev->state->fifo_on) {
    (void)prv_lis2dw12_drain_fifo();
    if (s_dev->state->last_sample_valid) {
      memcpy(raw, s_dev->state->last_sample, sizeof(raw));
    }
  } else if (!prv_lis2dw12_read(LIS2DW12_OUT_X_L, raw, sizeof(raw))) {
    PBL_LOG_ERR("Failed to read sample");
  }

  for (uint8_t a = 0U; a < 3U; a++) {
    int16_t v;

    if ((wake_up_src & LIS2DW12_WAKE_UP_SRC_AXIS_WU(a)) == 0U) {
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

static void prv_lis2dw12_recover(void);

//! Single INT1 servicing pass; returns true if any INT source was handled.
//! fifo_progress is set when FIFO data was consumed (samples or overrun).
static bool prv_lis2dw12_service_int1(bool *fifo_progress) {
  bool ret;
  uint8_t val;
  uint8_t wake_up_src;
  bool action_taken = false;
  bool fifo_overrun = false;
  bool shake = false;
  uint8_t samples = 0U;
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
    ret = prv_lis2dw12_read(LIS2DW12_FIFO_SAMPLES, &val, 1);
    if (!ret) {
      PBL_LOG_ERR("Could not read FIFO_SAMPLES register");
      return false;
    }

    if ((val & LIS2DW12_FIFO_SAMPLES_FIFO_OVR) != 0U) {
      fifo_overrun = true;
    } else if ((val & LIS2DW12_FIFO_SAMPLES_FIFO_FTH) != 0U) {
      samples = PBL_MIN(PBL_FIELD_GET(LIS2DW12_FIFO_SAMPLES_DIFF_MASK, val), LIS2DW12_FIFO_SIZE);
      if (samples > 0U) {
        buf = prv_alloc_buf();
        if (buf == nullptr) {
          // The samples stay queued; the class tells when a buffer is free
          return true;
        }

        if (!prv_lis2dw12_read_fifo(buf, samples)) {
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
          timestamp_us = pbl_uptime_us();
        }
        s_dev->state->last_fifo_read_tick = pbl_uptime_ticks();
      }
    }
  }

  if (s_dev->state->shake_detection_enabled) {
    ret = prv_lis2dw12_read(LIS2DW12_WAKE_UP_SRC, &wake_up_src, 1);
    if (!ret) {
      PBL_LOG_ERR("Could not read WAKE_UP_SRC register");
      if (buf != nullptr) {
        pbl_sensor_buf_free(&s_dev->sensor, buf);
        prv_rate_reset();
      }
      return false;
    }

    shake = (wake_up_src & LIS2DW12_WAKE_UP_SRC_WU_IA) != 0U;
  }

  if (fifo_overrun) {
    PBL_LOG_WRN("FIFO overrun detected, recovering");
    prv_lis2dw12_recover();
    action_taken = true;
    *fifo_progress = true;
  } else if (samples > 0U) {
    prv_lis2dw12_process_samples(buf, samples, timestamp_us, timed);
    action_taken = true;
    *fifo_progress = true;
  }

  if (shake) {
    // WU_IA stays set while the wake-up condition persists (LIR), so only
    // dispatch on its assertion to avoid flooding events
    if (!s_dev->state->wu_active) {
      prv_lis2dw12_dispatch_shake(wake_up_src, int1_timed ? int1_time_us : pbl_uptime_us());
    }
    action_taken = true;
  }
  s_dev->state->wu_active = shake;

  if (!action_taken) {
    PBL_LOG_WRN("INT1 triggered but no action taken");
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

static void prv_lis2dw12_int1_work_handler(void) {
  bool fifo_progress = false;
  bool action_taken = prv_lis2dw12_service_int1(&fifo_progress);

  // Sources asserting while the pad is high produce no new edge: requeue on
  // FIFO progress, recover when nothing was serviced (stuck pad). A pad held
  // by a persistent wake-up condition is left to the stall watchdog.
  if (!pbl_gpio_get(&s_dev->int1_in)) {
    return;
  }

  if (fifo_progress) {
    prv_queue_work(prv_lis2dw12_int1_work_handler);
    return;
  }

  if (action_taken) {
    return;
  }

  // Retry once, a source may have asserted after the status reads
  action_taken = prv_lis2dw12_service_int1(&fifo_progress);
  if (fifo_progress) {
    prv_queue_work(prv_lis2dw12_int1_work_handler);
  } else if (!action_taken && pbl_gpio_get(&s_dev->int1_in)) {
    prv_lis2dw12_recover();
  }
}

static void prv_lis2dw12_int1_irq_handler(void *arg) {
  s_dev->state->int1_time_us = pbl_uptime_us();
  s_dev->state->int1_time_valid = true;
  // A rising edge proves the pad was low, i.e. the wake-up source deasserted
  s_dev->state->wu_active = false;
  // ... which also breaks any stuck-high streak the watchdog counted
  s_dev->state->shake_stuck_passes = 0U;
  prv_queue_work_from_isr(prv_lis2dw12_int1_work_handler);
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
    odr = LIS2DW12_CTRL1_ODR_PD;
    sampling_interval_us = 0UL;
  } else if (sampling_interval_us >= 80000UL) {
    odr = LIS2DW12_CTRL1_ODR_12HZ5;
    sampling_interval_us = 80000UL;
  } else if (sampling_interval_us >= 40000UL) {
    odr = LIS2DW12_CTRL1_ODR_25HZ;
    sampling_interval_us = 40000UL;
  } else if (sampling_interval_us >= 20000UL) {
    odr = LIS2DW12_CTRL1_ODR_50HZ;
    sampling_interval_us = 20000UL;
  } else if (sampling_interval_us >= 10000UL) {
    odr = LIS2DW12_CTRL1_ODR_100HZ;
    sampling_interval_us = 10000UL;
  } else {
    odr = LIS2DW12_CTRL1_ODR_200HZ;
    sampling_interval_us = 5000UL;
  }

  val = PBL_FIELD_PREP(LIS2DW12_CTRL1_LP_MODE_MASK, LIS2DW12_CTRL1_LP_MODE1) |
        PBL_FIELD_PREP(LIS2DW12_CTRL1_MODE_MASK, LIS2DW12_CTRL1_MODE_LP) |
        PBL_FIELD_PREP(LIS2DW12_CTRL1_ODR_MASK, odr);

  PBL_LOG_DBG("Configuring ODR to %" PRIu32 " ms (%" PRIu32 " mHz)", sampling_interval_us / 1000UL,
              sampling_interval_us > 0UL ? 1000000000UL / sampling_interval_us : 0UL);

  ret = prv_lis2dw12_write(LIS2DW12_CTRL1, &val, 1);
  if (!ret) {
    return ret;
  }

  if (sampling_interval_us != s_dev->state->sampling_interval_us) {
    s_dev->state->sampling_interval_us = sampling_interval_us;
    prv_rate_reset();
  }

  return true;
}

static bool prv_configure_int1(bool shake_detection_enabled, bool fifo_enabled) {
  bool ret;
  uint8_t ctrl4;
  uint8_t ctrl5;
  uint8_t ctrl7;

  ctrl4 = 0U;
  ctrl5 = 0U;

  if (shake_detection_enabled) {
    ctrl4 |= LIS2DW12_CTRL4_INT1_PAD_CTRL_INT1_WU;
  }

  if (fifo_enabled) {
    ctrl4 |= LIS2DW12_CTRL4_INT1_PAD_CTRL_INT1_FTH;
    ctrl5 |= LIS2DW12_CTRL5_INT2_PAD_CTRL_INT2_OVR;
  }

  ret = prv_lis2dw12_write(LIS2DW12_CTRL4_INT1_PAD_CTRL, &ctrl4, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL4_INT1_PAD_CTRL register");
    return ret;
  }

  PBL_LOG_DBG("INT1 configured: %02" PRIx8, ctrl4);

  ret = prv_lis2dw12_write(LIS2DW12_CTRL5_INT2_PAD_CTRL, &ctrl5, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL5_INT2_PAD_CTRL register");
    return ret;
  }

  PBL_LOG_DBG("INT2 configured: %02" PRIx8, ctrl5);

  ctrl7 = (ctrl4 == 0U && ctrl5 == 0U)
              ? 0U
              : LIS2DW12_CTRL7_INTERRUPTS_ENABLE | LIS2DW12_CTRL7_INT2_ON_INT1;
  ret = prv_lis2dw12_write(LIS2DW12_CTRL7, &ctrl7, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL7 register");
    return ret;
  }

  PBL_LOG_DBG("Enabled interrupts: %u", ctrl7 != 0U);

  return true;
}

static void prv_lis2dw12_recover_run(void) {
  uint8_t val;

  s_dev->state->recovery_deferred = false;
  prv_rate_reset();

  if (!prv_configure_int1(false, false)) {
    return;
  }

  // Salvage queued samples: the FIFO is not reset until a buffer took them
  if (s_dev->state->fifo_on && prv_lis2dw12_drain_fifo() == -ENOBUFS) {
    s_dev->state->recovery_deferred = true;
    return;
  }

  // Clear any latched function INT source while routing is quiesced
  if (!prv_lis2dw12_read(LIS2DW12_ALL_INT_SRC, &val, 1)) {
    PBL_LOG_ERR("Could not read ALL_INT_SRC register");
    return;
  }

  if (!prv_configure_odr(s_dev->state->req_interval_us, s_dev->state->shake_detection_enabled)) {
    PBL_LOG_ERR("Could not configure ODR");
    return;
  }

  if (s_dev->state->fifo_on) {
    if (!prv_lis2dw12_enable_fifo(s_dev->state->num_samples)) {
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
static void prv_lis2dw12_recover(void) {
  if (!s_dev->state->recovery_deferred) {
    s_dev->state->num_recoveries++;
    PBL_ANALYTICS_ADD(accel_stream_recovery_count, 1);
    PBL_LOG_WRN("Recovering accel stream (count %" PRIu32 ")", s_dev->state->num_recoveries);
  }

  prv_lis2dw12_recover_run();
}

static uint32_t prv_ms_since_last_fifo_read(void) {
  uint64_t ticks = pbl_uptime_ticks() - s_dev->state->last_fifo_read_tick;
  return (uint32_t)((ticks * 1000) / PBL_TICK_HZ);
}

static uint32_t prv_stall_threshold_ms(void) {
  return PBL_MAX(LIS2DW12_STALL_MARGIN * s_dev->state->int1_period_ms, LIS2DW12_STALL_MIN_MS);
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
                             LIS2DW12_SHAKE_WDT_PERIOD_S);
  }
}

//! Shared by the INT1 watchdog and the peek staleness trigger;
//! re-validates the stall at execution time.
static void prv_stall_check_work_cb(void) {
  uint32_t ms_since_last_read;

  s_dev->state->recovery_pending = false;

  // Sampling may have stopped between scheduling and execution
  if (!s_dev->state->fifo_on) {
    // Shake-only mode: re-run the servicing pass if the pad is stuck high
    // (reading the INT source clears the latch); escalate to a full recovery
    // after consecutive passes that never release it.
    if (s_dev->state->shake_detection_enabled && pbl_gpio_get(&s_dev->int1_in)) {
      prv_lis2dw12_int1_work_handler();
      // A pad released by the pass is healthy; count only a still-high pad
      if (!pbl_gpio_get(&s_dev->int1_in)) {
        s_dev->state->shake_stuck_passes = 0U;
      } else if (++s_dev->state->shake_stuck_passes >= LIS2DW12_SHAKE_STUCK_PASSES_MAX) {
        PBL_LOG_WRN("INT1 pad stuck high for %" PRIu8 " shake watchdog passes, recovering",
                    s_dev->state->shake_stuck_passes);
        prv_lis2dw12_recover();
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

  PBL_LOG_WRN("FIFO stream stalled for %" PRIu32 " ms", ms_since_last_read);
  prv_lis2dw12_recover();
}

static void prv_int1_wdt_cb(struct pbl_work *work) {
  prv_queue_work(prv_stall_check_work_cb);
}

// Wake-up threshold steps of a 64th of the full scale, 1 mg being 196133/20000 mm/s2
#define LIS2DW12_WK_THS_STEP_DEN (64 * 20000)

static int64_t prv_wk_ths_step_num(uint8_t range) {
  return (int64_t)s_range_mg[range] * 196133;
}

static int32_t prv_wk_ths_mm_s2(uint8_t raw, uint8_t range) {
  return (int32_t)((raw * prv_wk_ths_step_num(range) + LIS2DW12_WK_THS_STEP_DEN / 2) /
                   LIS2DW12_WK_THS_STEP_DEN);
}

//! Program the lowest wake-up threshold not below @p mm_s2 at a range
static int prv_write_wk_ths(int32_t mm_s2, uint8_t range) {
  const int64_t num = prv_wk_ths_step_num(range);
  // Smallest raw with prv_wk_ths_mm_s2(raw) >= mm_s2
  const int64_t steps =
      mm_s2 <= 0 ? 0
                 : (((int64_t)mm_s2 * 2 - 1) * LIS2DW12_WK_THS_STEP_DEN + 2 * num - 1) / (2 * num);
  const uint8_t raw = (uint8_t)PBL_MIN(steps, 63);
  const uint8_t val = PBL_FIELD_PREP(LIS2DW12_WAKE_UP_THS_WK_THS_MASK, raw);

  if (!prv_lis2dw12_write(LIS2DW12_WAKE_UP_THS, &val, 1)) {
    PBL_LOG_ERR("Could not write WAKE_UP_THS register");
    return -EIO;
  }

  s_dev->state->wk_ths_curr = raw;

  return 0;
}

static bool prv_write_range(uint8_t range) {
  const uint8_t val = PBL_FIELD_PREP(LIS2DW12_CTRL6_FS_MASK, s_range_fs[range]);

  if (!prv_lis2dw12_write(LIS2DW12_CTRL6, &val, 1)) {
    PBL_LOG_ERR("Could not write CTRL6 register");
    return false;
  }

  return true;
}

////////////////////////////////////////////////////////////////////////////////
// Accelerometer interface
////////////////////////////////////////////////////////////////////////////////

static int prv_init(const struct pbl_sensor *sensor) {
  bool ret;
  int err;
  uint8_t val;

  s_dev = PBL_CONTAINER_OF(sensor, const struct pbl_lis2dw12, sensor);
  s_dev->state->latency_us = PBL_SENSOR_LATENCY_NONE;
  s_dev->state->range = LIS2DW12_RANGE_DEFAULT;

  // Check device ID
  ret = prv_lis2dw12_read(LIS2DW12_WHO_AM_I, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not read WHO_AM_I register");
    return -ENODEV;
  }

  if (val != LIS2DW12_WHO_AM_I_VAL) {
    PBL_LOG_ERR("Unexpected id: 0x%02X!=0x%02X", val, LIS2DW12_WHO_AM_I_VAL);
    return -ENODEV;
  }

  // Perform a software reset (so we can rely on defaults)
  val = LIS2DW12_CTRL2_SOFT_RESET;
  ret = prv_lis2dw12_write(LIS2DW12_CTRL2, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL2 register");
    return -EIO;
  }

  pbl_busy_wait_us(LIS2DW12_RESET_TIME_US);

  do {
    ret = prv_lis2dw12_read(LIS2DW12_CTRL2, &val, 1);
    if (!ret) {
      PBL_LOG_ERR("Could not read CTRL2 register");
      return -EIO;
    }
  } while ((val & LIS2DW12_CTRL2_BOOT) != 0U);

  // The address LSB is SA0: a grounded SA0 leaks through its pull-up
  // (undocumented register, provided by the FAE)
  if ((s_dev->i2c.addr & LIS2DW12_ADDR_SA0) == 0U) {
    ret = prv_lis2dw12_read(LIS2DW12_UNDOC, &val, 1);
    if (!ret) {
      PBL_LOG_ERR("Failed to read LIS2DW12 register 0x17");
      return -EIO;
    }

    val |= LIS2DW12_UNDOC_ADDR_PULLUP_DIS;
    ret = prv_lis2dw12_write(LIS2DW12_UNDOC, &val, 1);
    if (!ret) {
      PBL_LOG_ERR("Failed to write LIS2DW12 register 0x17");
      return -EIO;
    }
  }

  // Single-data conversion via SLP_MODE_1, latch function IRQ
  val = LIS2DW12_CTRL3_SLP_MODE_SEL_SLP_MODE_1 | LIS2DW12_CTRL3_LIR;
  ret = prv_lis2dw12_write(LIS2DW12_CTRL3, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL3 register");
    return -EIO;
  }

  // Configure scale
  if (!prv_write_range(LIS2DW12_RANGE_DEFAULT)) {
    return -EIO;
  }

  // Configure wake-up threshold defaults
  val = PBL_FIELD_PREP(LIS2DW12_WAKE_UP_DUR_WAKE_DUR_MASK,
                       CONFIG_SENSOR_ACCEL_LIS2DW12_WK_DUR_DEFAULT);
  ret = prv_lis2dw12_write(LIS2DW12_WAKE_UP_DUR, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write WAKE_UP_DUR register");
    return -EIO;
  }

  val =
      PBL_FIELD_PREP(LIS2DW12_WAKE_UP_THS_WK_THS_MASK, CONFIG_SENSOR_ACCEL_LIS2DW12_WK_THS_DEFAULT);
  ret = prv_lis2dw12_write(LIS2DW12_WAKE_UP_THS, &val, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write WAKE_UP_THS register");
    return -EIO;
  }

  s_dev->state->wk_ths_curr = CONFIG_SENSOR_ACCEL_LIS2DW12_WK_THS_DEFAULT;
  s_dev->state->wk_ths_mm_s2 =
      prv_wk_ths_mm_s2(CONFIG_SENSOR_ACCEL_LIS2DW12_WK_THS_DEFAULT, LIS2DW12_RANGE_DEFAULT);

  pbl_wallclock_work_init(&s_dev->state->int1_wdt_timer, prv_int1_wdt_cb);

  if (s_dev->int1.intc == nullptr) {
    return 0;
  }

  err = pbl_gpio_configure(&s_dev->int1_in, PBL_GPIO_INPUT);
  if (err != 0) {
    PBL_LOG_ERR("Could not configure the INT1 input (%d)", err);
    return err;
  }

  err = pbl_intc_request(&s_dev->int1, prv_lis2dw12_int1_irq_handler, nullptr);
  if (err != 0) {
    PBL_LOG_ERR("Could not request INT1 (%d)", err);
    return err;
  }

  err = pbl_intc_enable(&s_dev->int1);
  if (err != 0) {
    PBL_LOG_ERR("Could not enable INT1 (%d)", err);
    return err;
  }

  return 0;
}

static int prv_set_num_samples(uint32_t num_samples);

static uint8_t prv_latency_frames(void) {
  const struct pbl_lis2dw12_state *state = s_dev->state;

  return (uint8_t)pbl_sensor_latency_to_frames(
      state->latency_us, (state->req_interval_us > 0U) ? state->sampling_interval_us : 0U,
      LIS2DW12_FIFO_WTM_MAX);
}

static int prv_set_sampling_interval(uint32_t interval_us, uint32_t *actual_us) {
  const bool was_streaming = s_dev->state->fifo_on;
  int ret;

  // Repeat calls must not reset the stall tracking
  if (interval_us != s_dev->state->req_interval_us) {
    uint8_t frames;

    // Report what was sampled at the old rate before changing it
    if (was_streaming) {
      prv_configure_int1(false, false);
      (void)prv_lis2dw12_drain_fifo();
    }

    s_dev->state->req_interval_us = interval_us;
    if (!prv_configure_odr(interval_us, s_dev->state->shake_detection_enabled)) {
      PBL_LOG_ERR("Could not configure ODR");
      return -EIO;
    }

    // The FIFO only batches while sampling; its watermark keeps to the report latency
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

  if (num_samples > 0U && s_dev->int1.intc == nullptr) {
    return -ENOTSUP;
  }

  // Limit to FIFO threshold
  if (num_samples > LIS2DW12_FIFO_WTM_MAX) {
    num_samples = LIS2DW12_FIFO_WTM_MAX;
  }

  // Disable all INT1 before changing FIFO threshold
  prv_configure_int1(false, false);

  // Config change invalidates any queued stall check; re-arm the peek trigger
  s_dev->state->recovery_pending = false;
  s_dev->state->recovery_deferred = false;

  // Salvage queued samples
  if (s_dev->state->fifo_on) {
    (void)prv_lis2dw12_drain_fifo();
  }

  // Nothing to batch until a sampling frequency is set
  stream = num_samples > 0U && s_dev->state->req_interval_us > 0U;
  s_dev->state->num_samples = num_samples;
  s_dev->state->fifo_on = false;

  if (!stream) {
    (void)prv_lis2dw12_bypass_fifo();
  } else {
    // Configure FIFO in CONT mode with threshold
    ret = prv_lis2dw12_enable_fifo((uint8_t)num_samples);
    if (!ret) {
      PBL_LOG_ERR("Could not enable FIFO");
      return -EIO;
    }

    s_dev->state->last_sample_valid = false;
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
  *read_ok = prv_lis2dw12_read(LIS2DW12_STATUS, &status, 1);
  return !*read_ok || (status & LIS2DW12_STATUS_DRDY) != 0U;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  int err = 0;
  bool ret;
  uint8_t ctrl1;
  uint8_t ctrl1_bck;
  uint8_t ctrl3;
  uint8_t *raw = frame->data;

  frame->chans = s_chans[s_dev->state->range];
  frame->num_chans = PBL_ARRAY_SIZE(s_chans[0]);

  // If sampling is active, the FIFO batches samples for subscribers, so the
  // cached sample can be a full watermark period old. The FIFO is read through
  // the output registers, so peeking those directly would steal a sample from
  // the stream; drain the FIFO instead, which refreshes the cached sample and
  // dispatches the queued samples to subscribers.
  if (s_dev->state->fifo_on) {
    // Self-heal: a stalled stream would otherwise freeze peek data forever
    if (!s_dev->state->recovery_pending &&
        (prv_ms_since_last_fifo_read() >= prv_stall_threshold_ms())) {
      s_dev->state->recovery_pending = true;
      prv_queue_work(prv_stall_check_work_cb);
    }

    (void)prv_lis2dw12_drain_fifo();

    if (!s_dev->state->last_sample_valid) {
      return -ENODATA;
    }
    memcpy(raw, s_dev->state->last_sample, LIS2DW12_SAMPLE_SIZE_BYTES);
    frame->timestamp_us = s_dev->state->last_sample_timestamp_us;
    return 0;
  }

  // Save CTRL1
  ret = prv_lis2dw12_read(LIS2DW12_CTRL1, &ctrl1_bck, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not read CTRL1 register");
    return -EIO;
  }

  // Configure single mode, ODR@50Hz (recommended ODR, see DT0102 rev1)
  ctrl1 = PBL_FIELD_PREP(LIS2DW12_CTRL1_MODE_MASK, LIS2DW12_CTRL1_MODE_SINGLE) |
          PBL_FIELD_PREP(LIS2DW12_CTRL1_ODR_MASK, LIS2DW12_CTRL1_ODR_50HZ);
  ret = prv_lis2dw12_write(LIS2DW12_CTRL1, &ctrl1, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL1 register");
    return -EIO;
  }

  // Trigger single measurement by setting SLP_MODE_1 bit
  ret = prv_lis2dw12_read(LIS2DW12_CTRL3, &ctrl3, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not read CTRL3 register");
    return -EIO;
  }

  ctrl3 |= LIS2DW12_CTRL3_SLP_MODE_1;
  ret = prv_lis2dw12_write(LIS2DW12_CTRL3, &ctrl3, 1);
  if (!ret) {
    PBL_LOG_ERR("Could not write CTRL3 register");
    return -EIO;
  }

  // Poll for data ready (timeout after 100ms, ~5x the expected 20ms at 50Hz ODR)
  bool read_ok;
  int rc = PBL_POLL_SLEEP_MS(prv_data_ready(&read_ok), LIS2DW12_DRDY_POLL_DELAY_MS,
                             LIS2DW12_DRDY_POLL_TIMEOUT_MS);
  if (!read_ok) {
    PBL_LOG_ERR("Could not read STATUS register");
    err = -EIO;
    goto end;
  }
  if (rc < 0) {
    PBL_LOG_ERR("DRDY timeout after %d ms", LIS2DW12_DRDY_POLL_TIMEOUT_MS);
    err = -EIO;
    goto end;
  }

  // Read sample
  ret = prv_lis2dw12_read(LIS2DW12_OUT_X_L, raw, LIS2DW12_SAMPLE_SIZE_BYTES);
  if (!ret) {
    PBL_LOG_ERR("Failed to read sample");
    err = -EIO;
    goto end;
  }

  frame->timestamp_us = pbl_uptime_us();

end:
  // Restore CTRL1 (back to previous state, e.g. power-down or shake ODR)
  (void)prv_lis2dw12_write(LIS2DW12_CTRL1, &ctrl1_bck, 1);

  return err;
}

static int prv_set_shake_detection(bool on) {
  bool ret;

  if (on && s_dev->int1.intc == nullptr) {
    return -ENOTSUP;
  }

  // Configure ODR (the requested interval, raised to 12.5Hz while detecting)
  ret = prv_configure_odr(s_dev->state->req_interval_us, on);
  if (!ret) {
    PBL_LOG_ERR("Could not configure ODR");
    return -EIO;
  }

  if (on) {
    uint8_t val;

    // WU_IA latches even while unrouted (e.g. on ODR startup transients);
    // clear it so a phantom shake is not dispatched on enable
    if (!prv_lis2dw12_read(LIS2DW12_ALL_INT_SRC, &val, 1)) {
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
  struct pbl_lis2dw12_state *state = s_dev->state;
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
  const struct pbl_lis2dw12_state *state = s_dev->state;

  // Nothing is applied until a sampling frequency is set
  if (state->latency_us < 0 || state->req_interval_us == 0U) {
    return state->latency_us;
  }

  return (int32_t)(state->num_samples * state->sampling_interval_us);
}

static int prv_set_latency(int32_t *latency_us) {
  struct pbl_lis2dw12_state *state = s_dev->state;
  uint8_t frames;
  bool stream;
  int ret;

  if (*latency_us >= 0 && s_dev->int1.intc == nullptr) {
    return -ENOTSUP;
  }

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
  struct pbl_lis2dw12_state *state = s_dev->state;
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
      (void)prv_lis2dw12_drain_fifo();
      if (!prv_lis2dw12_bypass_fifo()) {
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

    if (!prv_write_range(range)) {
      return -EIO;
    }
    state->range = range;
    state->last_sample_valid = false;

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

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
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
        *val = pbl_sensor_us_to_mhz(actual_us);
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

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = (s_dev->state->req_interval_us > 0U)
                 ? pbl_sensor_us_to_mhz(s_dev->state->sampling_interval_us)
                 : 0;
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = prv_applied_latency();
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = LIS2DW12_FIFO_SIZE;
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
      *val = s_ranges_mm_s2[s_dev->state->range];
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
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
    (void)prv_lis2dw12_drain_fifo();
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
    prv_lis2dw12_recover_run();
    return;
  }

  if (s_dev->state->drain_pending && s_dev->state->fifo_on) {
    (void)prv_lis2dw12_drain_fifo();
  }

  if (pbl_gpio_get(&s_dev->int1_in)) {
    prv_lis2dw12_int1_work_handler();
  }
}

const struct pbl_sensor_ops pbl_lis2dw12_ops = {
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

#include PBL_DT_INSTANCES(st_lis2dw12)
