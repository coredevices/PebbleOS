/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/sensor/accel/lis2dux12.h>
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

PBL_LOG_MODULE_DEFINE(driver_accel_lis2dux12, CONFIG_DRIVER_SENSOR_ACCEL_LOG_LEVEL);

/* Registers at the same address in both parts, with the fields used at the same place. */
#define REG_CTRL1         0x10U
#define REG_CTRL2         0x11U
#define REG_CTRL4         0x13U
#define REG_CTRL5         0x14U
#define REG_FIFO_CTRL     0x15U
#define REG_FIFO_WTM      0x16U
#define REG_INTERRUPT_CFG 0x17U
#define REG_WAKE_UP_THS   0x1CU
#define REG_WAKE_UP_DUR   0x1DU
#define REG_MD1_CFG       0x1FU
#define REG_WAKE_UP_SRC   0x21U
#define REG_STATUS        0x25U
#define REG_FIFO_STATUS1  0x26U
#define REG_OUT_X_L       0x28U

#define CTRL1_WU_XYZ_EN  PBL_GENMASK(2, 0)
#define CTRL1_IF_ADD_INC PBL_BIT(4)
#define CTRL1_SW_RESET   PBL_BIT(5)

#define CTRL2_INT1_FIFO_TH PBL_BIT(5)

#define CTRL4_SOC PBL_BIT(1)
#define CTRL4_BDU PBL_BIT(5)

#define CTRL5_FS_MASK      PBL_GENMASK(1, 0)
#define CTRL5_BW_MASK      PBL_GENMASK(3, 2)
#define CTRL5_ODR_MASK     PBL_GENMASK(7, 4)
#define CTRL5_ODR_PD       0x0U
#define CTRL5_ODR_12HZ5    0x5U
#define CTRL5_ODR_25HZ     0x6U
#define CTRL5_ODR_50HZ     0x7U
#define CTRL5_ODR_100HZ    0x8U
#define CTRL5_ODR_200HZ    0x9U
#define CTRL5_ODR_400HZ    0xAU
#define CTRL5_ODR_800HZ    0xBU
#define CTRL5_ODR_ONE_SHOT 0xFU

#define FIFO_CTRL_MODE_MASK   PBL_GENMASK(2, 0)
#define FIFO_CTRL_MODE_BYPASS 0x0U
#define FIFO_CTRL_MODE_CONT   0x6U

#define FIFO_WTM_FTH_MASK PBL_GENMASK(6, 0)

#define INTERRUPT_CFG_ENABLE PBL_BIT(0)
#define INTERRUPT_CFG_LIR    PBL_BIT(1)

#define WAKE_UP_THS_WK_THS_MASK PBL_GENMASK(5, 0)
#define WAKE_UP_THS_WK_THS_MAX  63

#define WAKE_UP_DUR_WAKE_DUR_MASK PBL_GENMASK(6, 5)

#define MD1_CFG_INT1_WU PBL_BIT(5)

#define WAKE_UP_SRC_WU_IA         PBL_BIT(3)
#define WAKE_UP_SRC_AXIS_WU(axis) PBL_BIT(2U - (axis))

#define STATUS_DRDY PBL_BIT(0)

#define FIFO_STATUS1_OVR PBL_BIT(6)
#define FIFO_STATUS1_WTM PBL_BIT(7)

/* WAKE_UP_SRC, TAP_SRC, SIXD_SRC and ALL_INT_SRC: reading them releases the latched interrupts.
 * STATUS and the two FIFO_STATUS follow. */
#define SRC_WAKE_UP      0U
#define SRC_NUM_INT      4U
#define SRC_FIFO_STATUS1 5U
#define SRC_FIFO_STATUS2 6U
#define SRC_NUM          7U

/* LIS2DU12 only. */
#define LIS2DU12_REG_IF_PU_CTRL             0x0CU
#define LIS2DU12_IF_PU_CTRL_SDO_PU_DIS      PBL_BIT(7)
#define LIS2DU12_FIFO_CTRL_ROUNDING_XYZ     PBL_BIT(7)
#define LIS2DU12_INTERRUPT_CFG_INT_SHORT_EN PBL_BIT(6)
#define LIS2DU12_REG_WHO_AM_I               0x43U
#define LIS2DU12_WHO_AM_I                   0x45U

/* LIS2DUX12 only. */
#define LIS2DUX12_REG_WHO_AM_I          0x0FU
#define LIS2DUX12_WHO_AM_I              0x47U
#define LIS2DUX12_CTRL4_FIFO_EN         PBL_BIT(3)
#define LIS2DUX12_CTRL4_EMB_FUNC_EN     PBL_BIT(4)
#define LIS2DUX12_FIFO_WTM_XL_ONLY      PBL_BIT(7)
#define LIS2DUX12_REG_FUNC_CFG_ACCESS   0x3FU
#define LIS2DUX12_FUNC_CFG_EMB_FUNC     PBL_BIT(7)
#define LIS2DUX12_REG_FIFO_DATA_OUT_TAG 0x40U
#define LIS2DUX12_REG_FIFO_BATCH_DEC    0x47U
#define LIS2DUX12_FIFO_BATCH_DEC_2      0x1U

/* LIS2DUX12 embedded functions registers, in place of the others with FUNC_CFG_EMB_FUNC. */
#define EMB_REG_PAGE_SEL       0x02U
#define EMB_REG_EN_A           0x04U
#define EMB_REG_EN_B           0x05U
#define EMB_REG_PAGE_ADDRESS   0x08U
#define EMB_REG_PAGE_VALUE     0x09U
#define EMB_REG_PAGE_RW        0x17U
#define EMB_REG_STEP_COUNTER_L 0x28U

#define EMB_PAGE_SEL_0       0x01U
#define EMB_EN_A_PEDO        PBL_BIT(3)
#define EMB_EN_B_MLC         PBL_BIT(4)
#define EMB_PAGE_RW_WRITE    PBL_BIT(6)
#define EMB_PAGE0_PEDO_CMD   0x5DU
#define EMB_PEDO_CMD_FP_REJ  PBL_BIT(2)
#define EMB_FUNC_EN_DELAY_MS 5U

/* The first access takes a LIS2DUX12 out of deep power-down, in 25 ms at most without answering;
 * a LIS2DU12 boots in 20 ms. */
#define BOOT_POLL_MS    25U
#define BOOT_TIMEOUT_MS 60U

#define RESET_POLL_MS    1U
#define RESET_TIMEOUT_MS 20U

/* Between writes to CTRL5 and FIFO_CTRL while powered down: 1.6 ms on the LIS2DU12. */
#define CTRL_SETTLE_PD_US 2000U
/* Turn-on time, on top of the sampling interval: 19 ms on the LIS2DU12. */
#define TURN_ON_US 20000U
/* 800 Hz has to go through 400 Hz before powering down. */
#define LEAVE_800HZ_MS 3U

#define ONE_SHOT_POLL_MS    5U
#define ONE_SHOT_TIMEOUT_MS 100U

/* Samples the wake-up filter takes to settle. */
#define WAKE_SETTLE_SAMPLES 5U
/* An interrupt comes this long before its sample and source registers may be read. */
#define WAKE_DATA_DELAY_US 150U

/* 1 mg is 9806.65 um/s2 = 196133 / 20, and full scale 2^15. */
#define UMS2_NUM(mg)    (((mg) / 10) * 196133)
#define UMS2_DEN        (2 * 32768)
#define MG_TO_MM_S2(mg) ((int32_t)(((mg) * 196133LL + 10000) / 20000))
#define WK_THS_STEP_DEN (64LL * 20000)
#define FIFO_TAG_SIZE   1U
#define NUM_RANGES      4U

#define ACCEL_CHAN(mod, offset, mg)                                                             \
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, mod, offset, PBL_SENSOR_FMT_S16_LE, UMS2_NUM(mg), UMS2_DEN, \
                  -6, 0)

#define ACCEL_CHANS(mg, offset)                                                               \
  ACCEL_CHAN(PBL_SENSOR_MOD_X, (offset), mg), ACCEL_CHAN(PBL_SENSOR_MOD_Y, (offset) + 2, mg), \
      ACCEL_CHAN(PBL_SENSOR_MOD_Z, (offset) + 4, mg)

#define RANGE_CHANS(offset)                                                                  \
  {                                                                                          \
    {ACCEL_CHANS(2000, offset)}, {ACCEL_CHANS(4000, offset)}, {ACCEL_CHANS(8000, offset)}, { \
      ACCEL_CHANS(16000, offset)                                                             \
    }                                                                                        \
  }

#define STEPS_CHAN \
  PBL_SENSOR_CHAN(PBL_SENSOR_STEPS, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S32_LE, 1, 1, 0, 0)

#define RANGE_DEFAULT                                       \
  ((CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG == 4000)    ? 1U \
   : (CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG == 8000)  ? 2U \
   : (CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG == 16000) ? 3U \
                                                       : 0U)

static_assert(CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG == 2000 ||
                  CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG == 4000 ||
                  CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG == 8000 ||
                  CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG == 16000,
              "scale of 2000, 4000, 8000 or 16000 mg");

struct pbl_lis2dux12_part {
  uint8_t id_reg;
  uint8_t id;
  uint8_t ctrl4;
  uint8_t fifo_ctrl;
  uint8_t fifo_wtm;
  uint8_t int_cfg;
  uint8_t fifo_reg;
  uint8_t fifo_stride;
  /* Channels of a FIFO word, per range. */
  const struct pbl_sensor_chan (*fifo_chans)[3];
  bool has_steps;
};

/* Indexed by range, the value of the FS field. */
static const uint16_t s_range_mg[NUM_RANGES] = {2000U, 4000U, 8000U, 16000U};
static const int32_t s_ranges_mm_s2[NUM_RANGES] = {
  MG_TO_MM_S2(2000), MG_TO_MM_S2(4000), MG_TO_MM_S2(8000), MG_TO_MM_S2(16000)
};
static const struct pbl_sensor_chan s_chans[NUM_RANGES][3] = RANGE_CHANS(0);
static const struct pbl_sensor_chan s_tagged_chans[NUM_RANGES][3] = RANGE_CHANS(FIFO_TAG_SIZE);
static const struct pbl_sensor_chan s_steps_chan = STEPS_CHAN;

const struct pbl_sensor_chan pbl_lis2du12_chans[3] = {ACCEL_CHANS(
    CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG, 0)};
const struct pbl_sensor_chan pbl_lis2dux12_chans[4] = {
  ACCEL_CHANS(CONFIG_SENSOR_ACCEL_LIS2DUX12_SCALE_MG, 0), STEPS_CHAN
};

const struct pbl_lis2dux12_part pbl_lis2du12_part = {
  .id_reg = LIS2DU12_REG_WHO_AM_I,
  .id = LIS2DU12_WHO_AM_I,
  .ctrl4 = CTRL4_BDU,
  .fifo_ctrl = LIS2DU12_FIFO_CTRL_ROUNDING_XYZ,
  .int_cfg = INTERRUPT_CFG_ENABLE | INTERRUPT_CFG_LIR | LIS2DU12_INTERRUPT_CFG_INT_SHORT_EN,
  .fifo_reg = REG_OUT_X_L,
  .fifo_stride = LIS2DUX12_SAMPLE_SIZE_BYTES,
  .fifo_chans = s_chans,
};

const struct pbl_lis2dux12_part pbl_lis2dux12_part = {
  .id_reg = LIS2DUX12_REG_WHO_AM_I,
  .id = LIS2DUX12_WHO_AM_I,
  .ctrl4 = CTRL4_BDU | LIS2DUX12_CTRL4_FIFO_EN,
  .fifo_wtm = LIS2DUX12_FIFO_WTM_XL_ONLY,
  .int_cfg = INTERRUPT_CFG_ENABLE | INTERRUPT_CFG_LIR,
  .fifo_reg = LIS2DUX12_REG_FIFO_DATA_OUT_TAG,
  .fifo_stride = LIS2DUX12_FIFO_WORD_SIZE_BYTES,
  .fifo_chans = s_tagged_chans,
  .has_steps = true,
};

enum {
  RATE_OFF,
  RATE_12HZ5,
  RATE_25HZ,
};

/* Rates, ascending, with the widest bandwidth each takes. */
static const struct {
  uint32_t interval_us;
  uint8_t odr;
  uint8_t bw;
} s_rates[] = {
  [RATE_OFF] = {0U, CTRL5_ODR_PD, 0U},
  [RATE_12HZ5] = {80000U, CTRL5_ODR_12HZ5, 2U},
  [RATE_25HZ] = {40000U, CTRL5_ODR_25HZ, 1U},
  {20000U, CTRL5_ODR_50HZ, 0U},
  {10000U, CTRL5_ODR_100HZ, 0U},
  {5000U, CTRL5_ODR_200HZ, 0U},
  {2500U, CTRL5_ODR_400HZ, 0U},
  {1250U, CTRL5_ODR_800HZ, 0U},
};
static const int32_t s_freqs_mhz[] = {12500, 25000, 50000, 100000, 200000, 400000, 800000};
static const int32_t s_enables[] = {0, 1};

static_assert(PBL_ARRAY_SIZE(s_rates) == PBL_ARRAY_SIZE(s_freqs_mhz) + 1U);

static const struct pbl_lis2dux12 *prv_dev(const struct pbl_sensor *sensor) {
  return PBL_CONTAINER_OF(sensor, const struct pbl_lis2dux12, sensor);
}

static int prv_read_regs(const struct pbl_lis2dux12 *dev, uint8_t reg, uint8_t *data,
                         uint16_t len) {
  int ret;

  ret = pbl_i2c_burst_read(&dev->i2c, reg, data, len);
  if (ret != 0) {
    PBL_LOG_ERR("Could not read register 0x%02x (%d)", reg, ret);
  }

  return ret;
}

static int prv_write_reg(const struct pbl_lis2dux12 *dev, uint8_t reg, uint8_t val) {
  int ret;

  ret = pbl_i2c_reg_write_byte(&dev->i2c, reg, val);
  if (ret != 0) {
    PBL_LOG_ERR("Could not write register 0x%02x (%d)", reg, ret);
  }

  return ret;
}

static bool prv_has_int1(const struct pbl_lis2dux12 *dev) {
  return pbl_irq_spec_is_connected(&dev->int1);
}

////////////////////////////////////////////////////////////////////////////////
// Configuration
////////////////////////////////////////////////////////////////////////////////

/* The rate the part has to sample at, for the samples requested and what else needs it. */
static uint8_t prv_hw_rate(const struct pbl_lis2dux12_state *state) {
  uint8_t rate = state->rate;

  if (state->shake) {
    rate = PBL_MAX(rate, RATE_12HZ5);
  }

  if (state->steps) {
    rate = PBL_MAX(rate, RATE_25HZ);
  }

  return rate;
}

static uint8_t prv_target_ctrl5(const struct pbl_lis2dux12_state *state) {
  const uint8_t rate = prv_hw_rate(state);

  return (uint8_t)(PBL_FIELD_PREP(CTRL5_FS_MASK, state->range) |
                   PBL_FIELD_PREP(CTRL5_BW_MASK, s_rates[rate].bw) |
                   PBL_FIELD_PREP(CTRL5_ODR_MASK, s_rates[rate].odr));
}

/* The watermark for the report latency, 0 without batches to report. */
static uint8_t prv_target_wtm(const struct pbl_lis2dux12_state *state) {
  if (state->rate == RATE_OFF) {
    return 0U;
  }

  return (uint8_t)pbl_sensor_latency_to_frames(state->latency_us, s_rates[state->rate].interval_us,
                                               LIS2DUX12_FIFO_WTM_MAX);
}

/* The range of the samples being taken, which the one requested may not be yet. */
static uint8_t prv_applied_range(const struct pbl_lis2dux12_state *state) {
  return PBL_FIELD_GET(CTRL5_FS_MASK, state->ctrl5);
}

static bool prv_is_sampling(const struct pbl_lis2dux12_state *state) {
  return PBL_FIELD_GET(CTRL5_ODR_MASK, state->ctrl5) != CTRL5_ODR_PD;
}

/* The interval the part samples at. */
static uint32_t prv_hw_interval_us(const struct pbl_lis2dux12_state *state) {
  const uint8_t odr = PBL_FIELD_GET(CTRL5_ODR_MASK, state->ctrl5);

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_rates); i++) {
    if (s_rates[i].odr == odr) {
      return s_rates[i].interval_us;
    }
  }

  return 0U;
}

/* Wait until CTRL5 and FIFO_CTRL take a write, when the last one also has a sample out. */
static void prv_wait_ctrl(const struct pbl_lis2dux12 *dev) {
  const uint64_t now = pbl_uptime_us();

  if (now < dev->state->ctrl_free_us) {
    pbl_sleep_us((uint32_t)(dev->state->ctrl_free_us - now));
  }
}

static int prv_write_ctrl(const struct pbl_lis2dux12 *dev, uint8_t reg, uint8_t val,
                          uint32_t settle_us) {
  int ret;

  prv_wait_ctrl(dev);

  ret = prv_write_reg(dev, reg, val);
  if (ret != 0) {
    return ret;
  }

  dev->state->ctrl_free_us = pbl_uptime_us() + settle_us;

  return 0;
}

static int prv_write_ctrl5(const struct pbl_lis2dux12 *dev, uint8_t val) {
  struct pbl_lis2dux12_state *state = dev->state;
  uint32_t interval_us = prv_hw_interval_us(state);
  const uint8_t odr = PBL_FIELD_GET(CTRL5_ODR_MASK, val);
  int ret;

  ret = prv_write_ctrl(dev, REG_CTRL5, val, CTRL_SETTLE_PD_US);
  if (ret != 0) {
    return ret;
  }

  state->ctrl5 = val;

  /* A write applies at the end of a sampling interval, and turning on takes one more. */
  if (odr != CTRL5_ODR_PD) {
    interval_us = prv_hw_interval_us(state);
    state->ctrl_free_us += TURN_ON_US;
  }
  state->ctrl_free_us += interval_us + interval_us / 10U;

  return 0;
}

static int prv_power_down(const struct pbl_lis2dux12 *dev) {
  struct pbl_lis2dux12_state *state = dev->state;
  const uint8_t range = prv_applied_range(state);
  int ret;

  if (!prv_is_sampling(state)) {
    return 0;
  }

  if (PBL_FIELD_GET(CTRL5_ODR_MASK, state->ctrl5) == CTRL5_ODR_800HZ) {
    ret = prv_write_ctrl(dev, REG_CTRL5,
                         (uint8_t)(PBL_FIELD_PREP(CTRL5_ODR_MASK, CTRL5_ODR_400HZ) | range),
                         LEAVE_800HZ_MS * 1000U);
    if (ret != 0) {
      return ret;
    }
  }

  return prv_write_ctrl5(dev, PBL_FIELD_PREP(CTRL5_FS_MASK, range));
}

static void prv_interval_reset(struct pbl_lis2dux12_state *state) {
  pbl_sensor_rate_reset(&state->interval, s_rates[state->rate].interval_us);
  state->interval_frames = 0U;
}

/* Threshold steps are a 64th of the range. */
static int32_t prv_wk_ths_mm_s2(uint8_t raw, uint8_t range) {
  const int64_t num = (int64_t)s_range_mg[range] * 196133;

  return (int32_t)((raw * num + WK_THS_STEP_DEN / 2) / WK_THS_STEP_DEN);
}

/* Program the lowest threshold not below the one requested. */
static int prv_write_wk_ths(const struct pbl_lis2dux12 *dev) {
  struct pbl_lis2dux12_state *state = dev->state;
  uint8_t raw = 0U;
  int ret;

  while (raw < WAKE_UP_THS_WK_THS_MAX && prv_wk_ths_mm_s2(raw, state->range) < state->shake_mm_s2) {
    raw++;
  }

  ret = prv_write_reg(dev, REG_WAKE_UP_THS, PBL_FIELD_PREP(WAKE_UP_THS_WK_THS_MASK, raw));
  if (ret != 0) {
    return ret;
  }

  state->wk_ths = raw;

  return 0;
}

static int prv_unroute_int1(const struct pbl_lis2dux12 *dev) {
  int ret;

  ret = prv_write_reg(dev, REG_CTRL2, 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_reg(dev, REG_MD1_CFG, 0U);
  if (ret != 0) {
    return ret;
  }

  dev->state->shake_routed = false;

  return 0;
}

static int prv_route_int1(const struct pbl_lis2dux12 *dev) {
  struct pbl_lis2dux12_state *state = dev->state;
  uint8_t src[SRC_NUM_INT];
  int ret;

  ret = prv_write_reg(dev, REG_CTRL2, state->fifo_wtm > 0U ? CTRL2_INT1_FIFO_TH : 0U);
  if (ret != 0) {
    return ret;
  }

  if (state->shake == state->shake_routed) {
    return 0;
  }

  ret = prv_write_reg(dev, REG_CTRL1, CTRL1_IF_ADD_INC | (state->shake ? CTRL1_WU_XYZ_EN : 0U));
  if (ret != 0) {
    return ret;
  }

  /* A source may be latched from before. */
  ret = prv_read_regs(dev, REG_WAKE_UP_SRC, src, sizeof(src));
  if (ret != 0) {
    return ret;
  }

  /* The first samples of the filter look like a motion. */
  state->shake_valid_us = PBL_MAX(state->ctrl_free_us, pbl_uptime_us()) +
                          (uint64_t)WAKE_SETTLE_SAMPLES * prv_hw_interval_us(state);
  state->wake_active = false;

  ret = prv_write_reg(dev, REG_MD1_CFG, state->shake ? MD1_CFG_INT1_WU : 0U);
  if (ret != 0) {
    return ret;
  }

  state->shake_routed = state->shake;

  return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Step counter
////////////////////////////////////////////////////////////////////////////////

/* Swap the registers for those of the embedded functions, or back. */
static int prv_emb_access(const struct pbl_lis2dux12 *dev, bool on) {
  return prv_write_reg(dev, LIS2DUX12_REG_FUNC_CFG_ACCESS, on ? LIS2DUX12_FUNC_CFG_EMB_FUNC : 0U);
}

static int prv_emb_write(const struct pbl_lis2dux12 *dev, const uint8_t (*regs)[2], size_t num) {
  int ret;
  int err;

  ret = prv_emb_access(dev, true);

  for (size_t i = 0U; ret == 0 && i < num; i++) {
    ret = prv_write_reg(dev, regs[i][0], regs[i][1]);
  }

  err = prv_emb_access(dev, false);

  return (ret != 0) ? ret : err;
}

static int prv_read_step_counter(const struct pbl_lis2dux12 *dev, uint16_t *count) {
  uint8_t raw[2];
  int ret;
  int err;

  ret = prv_emb_access(dev, true);
  if (ret == 0) {
    ret = prv_read_regs(dev, EMB_REG_STEP_COUNTER_L, raw, sizeof(raw));
  }

  err = prv_emb_access(dev, false);
  if (ret != 0 || err != 0) {
    return (ret != 0) ? ret : err;
  }

  *count = pbl_get_le16(raw);

  return 0;
}

/* Add the steps counted since the last time. */
static int prv_update_steps(const struct pbl_lis2dux12 *dev) {
  struct pbl_lis2dux12_state *state = dev->state;
  uint16_t count;
  int ret;

  ret = prv_read_step_counter(dev, &count);
  if (ret != 0) {
    return ret;
  }

  state->steps_total += (uint16_t)(count - state->steps_hw);
  state->steps_hw = count;

  return 0;
}

static int prv_start_steps(const struct pbl_lis2dux12 *dev) {
  static const uint8_t s_regs[][2] = {
    {EMB_REG_PAGE_RW, EMB_PAGE_RW_WRITE},
    {EMB_REG_PAGE_SEL, EMB_PAGE_SEL_0},
    {EMB_REG_PAGE_ADDRESS, EMB_PAGE0_PEDO_CMD},
    {EMB_REG_PAGE_VALUE, EMB_PEDO_CMD_FP_REJ},
    {EMB_REG_PAGE_RW, 0U},
    {EMB_REG_EN_A, EMB_EN_A_PEDO},
    {EMB_REG_EN_B, EMB_EN_B_MLC},
  };
  struct pbl_lis2dux12_state *state = dev->state;
  int ret;

  ret = prv_write_reg(dev, REG_CTRL4, dev->part->ctrl4 | LIS2DUX12_CTRL4_EMB_FUNC_EN);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(EMB_FUNC_EN_DELAY_MS);

  ret = prv_emb_write(dev, s_regs, PBL_ARRAY_SIZE(s_regs));
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_step_counter(dev, &state->steps_hw);
  if (ret != 0) {
    return ret;
  }

  state->steps_on = true;

  return 0;
}

static int prv_stop_steps(const struct pbl_lis2dux12 *dev) {
  static const uint8_t s_regs[][2] = {
    {EMB_REG_EN_A, 0U},
    {EMB_REG_EN_B, 0U},
  };
  int ret;

  ret = prv_update_steps(dev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_emb_write(dev, s_regs, PBL_ARRAY_SIZE(s_regs));
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_reg(dev, REG_CTRL4, dev->part->ctrl4);
  if (ret != 0) {
    return ret;
  }

  dev->state->steps_on = false;

  return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Samples
////////////////////////////////////////////////////////////////////////////////

/* Report the samples of the FIFO, its level at @p time_us being the watermark if @p timed.
 * Returns -ENOBUFS if no buffer was free for them: the buf_ready operation goes on. */
static int prv_report_fifo(const struct pbl_lis2dux12 *dev, uint8_t level, bool timed,
                           uint64_t time_us) {
  const struct pbl_lis2dux12_part *part = dev->part;
  struct pbl_lis2dux12_state *state = dev->state;
  const uint8_t num = PBL_MIN(level, LIS2DUX12_FIFO_SIZE);
  const uint8_t range = prv_applied_range(state);
  uint8_t reg = part->fifo_reg;
  uint8_t *buf;
  int ret;

  if (num == 0U) {
    return 0;
  }

  buf = pbl_sensor_buf_alloc(&dev->sensor, nullptr);
  if (buf == nullptr) {
    PBL_LOG_DBG("No free buffer, leaving samples in the FIFO");
    return -ENOBUFS;
  }

  struct pbl_i2c_msg msgs[] = {
    {.buf = &reg, .len = 1U, .flags = PBL_I2C_MSG_WRITE},
    {.buf = buf,
     .len = (uint32_t)num * part->fifo_stride,
     .flags = PBL_I2C_MSG_READ | PBL_I2C_MSG_DMA_SAFE},
  };

  ret = pbl_i2c_transfer(&dev->i2c, msgs, PBL_ARRAY_SIZE(msgs));
  if (ret != 0) {
    PBL_LOG_ERR("Could not read the FIFO (%d)", ret);
    pbl_sensor_buf_free(&dev->sensor, buf);
    prv_interval_reset(state);
    return ret;
  }

  state->interval_frames += num;
  if (timed) {
    time_us += (uint64_t)(num - state->fifo_wtm) * state->interval.interval_us;
    pbl_sensor_rate_update(&state->interval, time_us, state->interval_frames);
    state->interval_frames = 0U;
  } else {
    time_us = pbl_uptime_us();
  }

  memcpy(state->last_sample,
         &buf[(num - 1U) * part->fifo_stride + part->fifo_chans[range][0].offset],
         sizeof(state->last_sample));
  state->last_sample_us = time_us;
  state->last_sample_valid = true;

  const struct pbl_sensor_batch batch = {
    .data = buf,
    .chans = part->fifo_chans[range],
    .num_chans = PBL_ARRAY_SIZE(part->fifo_chans[range]),
    .stride = part->fifo_stride,
    .num_frames = num,
    .timestamp_us = time_us,
    .interval_us = state->interval.interval_us,
  };

  pbl_sensor_report(&dev->sensor, &batch);

  return 0;
}

static int prv_drain_fifo(const struct pbl_lis2dux12 *dev) {
  uint8_t status[2];
  int ret;

  if (dev->state->fifo_wtm == 0U) {
    return 0;
  }

  ret = prv_read_regs(dev, REG_FIFO_STATUS1, status, sizeof(status));
  if (ret != 0) {
    return ret;
  }

  /* The interrupt the FIFO may have raised no longer tells when it was at the watermark. */
  dev->state->int1_time_valid = false;

  return prv_report_fifo(dev, status[1], false, 0U);
}

/* Reconfigure the part from power-down, the only state it takes most settings in. */
static int prv_restart(const struct pbl_lis2dux12 *dev, uint8_t ctrl5, uint8_t wtm) {
  const struct pbl_lis2dux12_part *part = dev->part;
  struct pbl_lis2dux12_state *state = dev->state;
  int ret;

  ret = prv_unroute_int1(dev);
  if (ret != 0) {
    return ret;
  }

  /* Report what was sampled with the old settings. */
  (void)prv_drain_fifo(dev);

  ret = prv_power_down(dev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_ctrl(dev, REG_FIFO_CTRL,
                       part->fifo_ctrl | PBL_FIELD_PREP(FIFO_CTRL_MODE_MASK, FIFO_CTRL_MODE_BYPASS),
                       CTRL_SETTLE_PD_US);
  if (ret != 0) {
    return ret;
  }

  state->fifo_wtm = 0U;
  state->int1_time_valid = false;
  state->last_sample_valid = false;

  if (state->steps != state->steps_on) {
    ret = state->steps ? prv_start_steps(dev) : prv_stop_steps(dev);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_write_wk_ths(dev);
  if (ret != 0) {
    return ret;
  }

  if (wtm > 0U) {
    if (part->has_steps) {
      /* Steps are counted at 25 Hz: queue half of the samples for 12.5 Hz. */
      ret = prv_write_reg(dev, LIS2DUX12_REG_FIFO_BATCH_DEC,
                          prv_hw_rate(state) != state->rate ? LIS2DUX12_FIFO_BATCH_DEC_2 : 0U);
      if (ret != 0) {
        return ret;
      }
    }

    ret = prv_write_reg(dev, REG_FIFO_WTM, part->fifo_wtm | PBL_FIELD_PREP(FIFO_WTM_FTH_MASK, wtm));
    if (ret != 0) {
      return ret;
    }

    ret = prv_write_ctrl(dev, REG_FIFO_CTRL,
                         part->fifo_ctrl | PBL_FIELD_PREP(FIFO_CTRL_MODE_MASK, FIFO_CTRL_MODE_CONT),
                         CTRL_SETTLE_PD_US);
    if (ret != 0) {
      return ret;
    }
  }

  prv_interval_reset(state);

  ret = prv_write_ctrl5(dev, ctrl5);
  if (ret != 0) {
    return ret;
  }

  state->fifo_wtm = wtm;

  PBL_LOG_DBG("Sampling every %" PRIu32 " us, %u mg, FIFO watermark %u", prv_hw_interval_us(state),
              s_range_mg[state->range], wtm);

  return 0;
}

/* Bring the part to the settings requested. */
static int prv_apply(const struct pbl_lis2dux12 *dev) {
  struct pbl_lis2dux12_state *state = dev->state;
  const uint8_t ctrl5 = prv_target_ctrl5(state);
  const uint8_t wtm = prv_target_wtm(state);
  int ret;

  if (ctrl5 != state->ctrl5 || (wtm > 0U) != (state->fifo_wtm > 0U) ||
      state->steps != state->steps_on ||
      (wtm > 0U && state->interval.nominal_us != s_rates[state->rate].interval_us)) {
    ret = prv_restart(dev, ctrl5, wtm);
    if (ret != 0) {
      return ret;
    }
  } else if (wtm != state->fifo_wtm) {
    (void)prv_drain_fifo(dev);
    ret = prv_write_reg(dev, REG_FIFO_WTM,
                        dev->part->fifo_wtm | PBL_FIELD_PREP(FIFO_WTM_FTH_MASK, wtm));
    if (ret != 0) {
      return ret;
    }
    state->fifo_wtm = wtm;
  }

  return prv_route_int1(dev);
}

////////////////////////////////////////////////////////////////////////////////
// INT1
////////////////////////////////////////////////////////////////////////////////

static bool prv_take_int1_time(struct pbl_lis2dux12_state *state, uint64_t *time_us) {
  bool valid;

  pbl_irq_lock();
  valid = state->int1_time_valid;
  *time_us = state->int1_time_us;
  state->int1_time_valid = false;
  pbl_irq_unlock();

  return valid;
}

static void prv_report_shake(const struct pbl_lis2dux12 *dev, uint8_t src, uint64_t time_us) {
  struct pbl_lis2dux12_state *state = dev->state;
  uint8_t raw[LIS2DUX12_SAMPLE_SIZE_BYTES] = {0U};
  uint8_t axis = 2U;
  int32_t val = 0;

  if (state->last_sample_valid) {
    memcpy(raw, state->last_sample, sizeof(raw));
  } else if (state->fifo_wtm == 0U) {
    (void)prv_read_regs(dev, REG_OUT_X_L, raw, sizeof(raw));
  }

  for (uint8_t a = 0U; a < 3U; a++) {
    const int32_t v = (int16_t)pbl_get_le16(&raw[a * 2U]);

    if ((src & WAKE_UP_SRC_AXIS_WU(a)) != 0U && PBL_ABS(v) >= PBL_ABS(val)) {
      axis = a;
      val = v;
    }
  }

  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = (enum pbl_sensor_mod)(PBL_SENSOR_MOD_X + axis),
    .direction = (val < 0) ? -1 : 1,
    .timestamp_us = time_us,
  };

  pbl_sensor_report_event(&dev->sensor, &event);
}

/* Called with the device locked. */
static void prv_service(const struct pbl_lis2dux12 *dev) {
  struct pbl_lis2dux12_state *state = dev->state;
  uint8_t src[SRC_NUM];
  uint64_t now;
  uint64_t int1_us;
  bool int1_timed;
  bool wake;
  bool shake;
  int ret = 0;

  if (state->fifo_wtm == 0U && !state->shake_routed) {
    return;
  }

  int1_timed = prv_take_int1_time(state, &int1_us);
  now = pbl_uptime_us();
  if (!int1_timed) {
    int1_us = now;
  }

  if (state->shake_routed && now - int1_us < WAKE_DATA_DELAY_US) {
    pbl_busy_wait_us((uint32_t)(WAKE_DATA_DELAY_US - (now - int1_us)));
  }

  if (prv_read_regs(dev, REG_WAKE_UP_SRC, src, sizeof(src)) == 0) {
    wake = state->shake_routed && (src[SRC_WAKE_UP] & WAKE_UP_SRC_WU_IA) != 0U;
    shake = wake && !state->wake_active && int1_us >= state->shake_valid_us;
    state->wake_active = wake;

    if (state->fifo_wtm > 0U) {
      const bool ovr = (src[SRC_FIFO_STATUS1] & FIFO_STATUS1_OVR) != 0U;
      const bool full = (src[SRC_FIFO_STATUS1] & FIFO_STATUS1_WTM) != 0U;

      if (ovr) {
        PBL_LOG_WRN("FIFO overrun, samples lost");
        prv_interval_reset(state);
      }

      /* A shake needs the latest sample. */
      if (ovr || full || shake) {
        ret = prv_report_fifo(
            dev, src[SRC_FIFO_STATUS2],
            int1_timed && full && !ovr && !wake && src[SRC_FIFO_STATUS2] >= state->fifo_wtm,
            int1_us);
      }
    }

    if (shake) {
      prv_report_shake(dev, src[SRC_WAKE_UP], int1_us);
    }
  }

  /* No edge comes while a source stays asserted. Without a buffer the class tells when to go on. */
  if (ret != -ENOBUFS && pbl_gpio_get(&dev->int1_in) > 0) {
    pbl_delayed_work_reschedule(
        &pbl_sys_workq_high, &state->recheck,
        PBL_TICKS(pbl_ms_to_ticks(PBL_DIV_ROUND_UP(prv_hw_interval_us(state), 1000U))));
  }
}

static void prv_service_locked(const struct pbl_lis2dux12 *dev) {
  pbl_sensor_lock(&dev->sensor);
  prv_service(dev);
  pbl_sensor_unlock(&dev->sensor);
}

static void prv_work_fn(struct pbl_work *work) {
  prv_service_locked(PBL_CONTAINER_OF(work, struct pbl_lis2dux12_state, work)->dev);
}

static void prv_recheck_fn(struct pbl_work *work) {
  prv_service_locked(PBL_CONTAINER_OF(work, struct pbl_lis2dux12_state, recheck.work)->dev);
}

static void prv_int1_handler(void *arg) {
  struct pbl_lis2dux12_state *state = arg;

  state->int1_time_us = pbl_uptime_us();
  state->int1_time_valid = true;
  /* The pad was low, so the wake-up condition had ended. */
  state->wake_active = false;
  pbl_work_submit(&pbl_sys_workq_high, &state->work);
}

////////////////////////////////////////////////////////////////////////////////
// Sensor operations
////////////////////////////////////////////////////////////////////////////////

static bool prv_answers(const struct pbl_lis2dux12 *dev, uint8_t *id) {
  return pbl_i2c_reg_read_byte(&dev->i2c, dev->part->id_reg, id) == 0;
}

static bool prv_reset_done(const struct pbl_lis2dux12 *dev) {
  uint8_t ctrl1;

  return pbl_i2c_reg_read_byte(&dev->i2c, REG_CTRL1, &ctrl1) == 0 && (ctrl1 & CTRL1_SW_RESET) == 0U;
}

static int prv_init_int1(const struct pbl_lis2dux12 *dev) {
  int ret;

  if (dev->int1.type != PBL_IRQ_TYPE_EDGE_RISING) {
    PBL_LOG_ERR("INT1 has to be a rising edge interrupt");
    return -EINVAL;
  }

  ret = pbl_gpio_configure(&dev->int1_in, PBL_GPIO_INPUT);
  if (ret != 0) {
    PBL_LOG_ERR("Could not configure the INT1 input (%d)", ret);
    return ret;
  }

  ret = pbl_intc_request(&dev->int1, prv_int1_handler, dev->state);
  if (ret != 0) {
    PBL_LOG_ERR("Could not request INT1 (%d)", ret);
    return ret;
  }

  ret = pbl_intc_enable(&dev->int1);
  if (ret != 0) {
    PBL_LOG_ERR("Could not enable INT1 (%d)", ret);
  }

  return ret;
}

static int prv_init(const struct pbl_sensor *sensor) {
  const struct pbl_lis2dux12 *dev = prv_dev(sensor);
  const struct pbl_lis2dux12_part *part = dev->part;
  struct pbl_lis2dux12_state *state = dev->state;
  uint8_t id = 0U;
  int ret;

  state->dev = dev;
  state->latency_us = PBL_SENSOR_LATENCY_NONE;
  state->range = RANGE_DEFAULT;
  state->shake_mm_s2 =
      prv_wk_ths_mm_s2(CONFIG_SENSOR_ACCEL_LIS2DUX12_WK_THS_DEFAULT, RANGE_DEFAULT);
  pbl_work_init(&state->work, prv_work_fn);
  pbl_delayed_work_init(&state->recheck, prv_recheck_fn);

  ret = PBL_POLL_SLEEP_MS(prv_answers(dev, &id), BOOT_POLL_MS, BOOT_TIMEOUT_MS);
  if (ret != 0) {
    PBL_LOG_ERR("No answer from the part");
    return -ENODEV;
  }

  if (id != part->id) {
    PBL_LOG_ERR("Unexpected id: 0x%02x!=0x%02x", id, part->id);
    return -ENODEV;
  }

  ret = prv_write_reg(dev, REG_CTRL1, CTRL1_SW_RESET);
  if (ret != 0) {
    return ret;
  }

  ret = PBL_POLL_SLEEP_MS(prv_reset_done(dev), RESET_POLL_MS, RESET_TIMEOUT_MS);
  if (ret != 0) {
    PBL_LOG_ERR("Reset timeout");
    return ret;
  }

  /* The SDO pin sets the last bit of the address, and leaks through its pull-up when grounded. */
  if (part == &pbl_lis2du12_part && (dev->i2c.addr & PBL_BIT(0)) == 0U) {
    ret = prv_write_reg(dev, LIS2DU12_REG_IF_PU_CTRL, LIS2DU12_IF_PU_CTRL_SDO_PU_DIS);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_write_reg(dev, REG_CTRL1, CTRL1_IF_ADD_INC);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_reg(dev, REG_CTRL4, part->ctrl4);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_reg(dev, REG_INTERRUPT_CFG, part->int_cfg);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_reg(
      dev, REG_WAKE_UP_DUR,
      PBL_FIELD_PREP(WAKE_UP_DUR_WAKE_DUR_MASK, CONFIG_SENSOR_ACCEL_LIS2DUX12_WK_DUR_DEFAULT));
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_wk_ths(dev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_ctrl5(dev, prv_target_ctrl5(state));
  if (ret != 0) {
    return ret;
  }

  return prv_has_int1(dev) ? prv_init_int1(dev) : 0;
}

static bool prv_data_ready(const struct pbl_lis2dux12 *dev, int *err) {
  uint8_t status = 0U;

  *err = prv_read_regs(dev, REG_STATUS, &status, 1U);

  return *err != 0 || (status & STATUS_DRDY) != 0U;
}

static int prv_one_shot(const struct pbl_lis2dux12 *dev, uint8_t *raw) {
  const uint8_t fs = PBL_FIELD_PREP(CTRL5_FS_MASK, prv_applied_range(dev->state));
  int err = 0;
  int ret;

  /* Reading a sample left from before clears its data ready flag. */
  ret = prv_read_regs(dev, REG_OUT_X_L, raw, LIS2DUX12_SAMPLE_SIZE_BYTES);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_ctrl(dev, REG_CTRL5, PBL_FIELD_PREP(CTRL5_ODR_MASK, CTRL5_ODR_ONE_SHOT) | fs,
                       CTRL_SETTLE_PD_US);
  if (ret != 0) {
    return ret;
  }

  prv_wait_ctrl(dev);

  ret = prv_write_reg(dev, REG_CTRL4, dev->part->ctrl4 | CTRL4_SOC);
  if (ret == 0) {
    ret = PBL_POLL_SLEEP_MS(prv_data_ready(dev, &err), ONE_SHOT_POLL_MS, ONE_SHOT_TIMEOUT_MS);
    if (ret != 0) {
      PBL_LOG_ERR("No sample after %u ms", ONE_SHOT_TIMEOUT_MS);
    } else {
      ret = err;
    }
  }

  if (ret == 0) {
    ret = prv_read_regs(dev, REG_OUT_X_L, raw, LIS2DUX12_SAMPLE_SIZE_BYTES);
  }

  err = prv_write_ctrl(dev, REG_CTRL5, fs, CTRL_SETTLE_PD_US);

  return (ret != 0) ? ret : err;
}

static int prv_read_accel(const struct pbl_lis2dux12 *dev, struct pbl_sensor_frame *frame) {
  struct pbl_lis2dux12_state *state = dev->state;
  int ret;

  frame->chans = s_chans[prv_applied_range(state)];
  frame->num_chans = PBL_ARRAY_SIZE(s_chans[0]);

  /* The latest sample is in the FIFO: report those before it. */
  if (state->fifo_wtm > 0U) {
    (void)prv_drain_fifo(dev);
    if (!state->last_sample_valid) {
      return -ENODATA;
    }

    memcpy(frame->data, state->last_sample, sizeof(state->last_sample));
    frame->timestamp_us = state->last_sample_us;
    return 0;
  }

  if (prv_is_sampling(state)) {
    prv_wait_ctrl(dev);
    ret = prv_read_regs(dev, REG_OUT_X_L, frame->data, LIS2DUX12_SAMPLE_SIZE_BYTES);
  } else {
    ret = prv_one_shot(dev, frame->data);
  }

  frame->timestamp_us = pbl_uptime_us();

  return ret;
}

static int prv_read_steps(const struct pbl_lis2dux12 *dev, struct pbl_sensor_frame *frame) {
  int ret;

  if (dev->state->steps_on) {
    ret = prv_update_steps(dev);
    if (ret != 0) {
      return ret;
    }
  }

  frame->chans = &s_steps_chan;
  frame->num_chans = 1U;
  frame->timestamp_us = pbl_uptime_us();
  pbl_put_le32((uint32_t)dev->state->steps_total, frame->data);

  return 0;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  const struct pbl_lis2dux12 *dev = prv_dev(sensor);

  return (type == PBL_SENSOR_STEPS) ? prv_read_steps(dev, frame) : prv_read_accel(dev, frame);
}

static int32_t prv_applied_latency(const struct pbl_lis2dux12_state *state) {
  /* Nothing is applied until a sampling frequency is set. */
  if (state->latency_us < 0 || state->rate == RATE_OFF) {
    return state->latency_us;
  }

  return (int32_t)(state->fifo_wtm * s_rates[state->rate].interval_us);
}

static int prv_set_frequency(const struct pbl_lis2dux12 *dev, int32_t *mhz) {
  uint8_t rate = RATE_OFF;
  int ret;

  if (*mhz < 0) {
    return -EINVAL;
  }

  if (*mhz > 0) {
    rate = RATE_12HZ5;
    while (rate < PBL_ARRAY_SIZE(s_freqs_mhz) && s_freqs_mhz[rate - 1U] < *mhz) {
      rate++;
    }
  }

  dev->state->rate = rate;
  ret = prv_apply(dev);
  if (ret != 0) {
    return ret;
  }

  *mhz = (rate == RATE_OFF) ? 0 : s_freqs_mhz[rate - 1U];

  return 0;
}

static int prv_set_latency(const struct pbl_lis2dux12 *dev, int32_t *latency_us) {
  int ret;

  if (*latency_us >= 0 && !prv_has_int1(dev)) {
    return -ENOTSUP;
  }

  dev->state->latency_us = (*latency_us < 0) ? PBL_SENSOR_LATENCY_NONE : *latency_us;
  ret = prv_apply(dev);
  if (ret != 0) {
    return ret;
  }

  *latency_us = prv_applied_latency(dev->state);

  return 0;
}

static int prv_set_range(const struct pbl_lis2dux12 *dev, int32_t *mm_s2) {
  uint8_t range = 0U;
  int ret;

  while (range < NUM_RANGES - 1U && s_ranges_mm_s2[range] < *mm_s2) {
    range++;
  }

  dev->state->range = range;
  ret = prv_apply(dev);
  if (ret != 0) {
    return ret;
  }

  *mm_s2 = s_ranges_mm_s2[range];

  return 0;
}

static int prv_set_steps(const struct pbl_lis2dux12 *dev, int32_t *on) {
  int ret;

  dev->state->steps = *on != 0;
  ret = prv_apply(dev);
  if (ret != 0) {
    return ret;
  }

  *on = dev->state->steps ? 1 : 0;

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  const struct pbl_lis2dux12 *dev = prv_dev(sensor);

  if (spec.type == PBL_SENSOR_STEPS) {
    return (attr == PBL_SENSOR_ATTR_ENABLE) ? prv_set_steps(dev, val) : -ENOTSUP;
  }

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      return prv_set_frequency(dev, val);
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      return prv_set_latency(dev, val);
    case PBL_SENSOR_ATTR_RANGE:
      return prv_set_range(dev, val);
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  const struct pbl_lis2dux12_state *state = prv_dev(sensor)->state;

  if (spec.type == PBL_SENSOR_STEPS) {
    if (attr != PBL_SENSOR_ATTR_ENABLE) {
      return -ENOTSUP;
    }
    *val = state->steps ? 1 : 0;
    return 0;
  }

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = (state->rate == RATE_OFF) ? 0 : s_freqs_mhz[state->rate - 1U];
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = prv_applied_latency(state);
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = LIS2DUX12_FIFO_SIZE;
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
      *val = s_ranges_mm_s2[state->range];
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  avail->kind = PBL_SENSOR_AVAIL_LIST;

  if (spec.type == PBL_SENSOR_STEPS) {
    if (attr != PBL_SENSOR_ATTR_ENABLE) {
      return -ENOTSUP;
    }
    avail->num = PBL_ARRAY_SIZE(s_enables);
    avail->vals = s_enables;
    return 0;
  }

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      avail->num = PBL_ARRAY_SIZE(s_freqs_mhz);
      avail->vals = s_freqs_mhz;
      return 0;
    case PBL_SENSOR_ATTR_RANGE:
      avail->num = PBL_ARRAY_SIZE(s_ranges_mm_s2);
      avail->vals = s_ranges_mm_s2;
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  const struct pbl_lis2dux12 *dev = prv_dev(sensor);

  if (type != PBL_SENSOR_EVENT_SHAKE || (on && !prv_has_int1(dev))) {
    return -ENOTSUP;
  }

  dev->state->shake = on;

  return prv_apply(dev);
}

static int prv_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  const struct pbl_lis2dux12 *dev = prv_dev(sensor);
  struct pbl_lis2dux12_state *state = dev->state;
  int ret;

  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  state->shake_mm_s2 = PBL_MAX(*val, 0);
  ret = prv_write_wk_ths(dev);
  if (ret != 0) {
    return ret;
  }

  *val = prv_wk_ths_mm_s2(state->wk_ths, state->range);

  return 0;
}

static int prv_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  const struct pbl_lis2dux12_state *state = prv_dev(sensor)->state;

  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  *val = prv_wk_ths_mm_s2(state->wk_ths, state->range);

  return 0;
}

static int prv_flush(const struct pbl_sensor *sensor) {
  const int ret = prv_drain_fifo(prv_dev(sensor));

  /* Reported once a buffer is free. */
  return (ret == -ENOBUFS) ? 0 : ret;
}

static void prv_buf_ready(const struct pbl_sensor *sensor) {
  const struct pbl_lis2dux12 *dev = prv_dev(sensor);

  if (prv_drain_fifo(dev) != -ENOBUFS) {
    prv_service(dev);
  }
}

const struct pbl_sensor_ops pbl_lis2dux12_ops = {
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

#include PBL_DT_INSTANCES(st_lis2du12)
#include PBL_DT_INSTANCES(st_lis2dux12)
