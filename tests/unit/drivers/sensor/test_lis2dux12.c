/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/intc/driver.h>
#include <pbl/drivers/sensor/accel/lis2dux12.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <fake_mutex.h>
#include <fake_work.h>
#include <pbl_test.h>

#define REG_CTRL1         0x10U
#define REG_CTRL2         0x11U
#define REG_CTRL4         0x13U
#define REG_CTRL5         0x14U
#define REG_FIFO_CTRL     0x15U
#define REG_FIFO_WTM      0x16U
#define REG_INTERRUPT_CFG 0x17U
#define REG_WAKE_UP_THS   0x1CU
#define REG_MD1_CFG       0x1FU
#define REG_WAKE_UP_SRC   0x21U
#define REG_ALL_INT_SRC   0x24U
#define REG_STATUS        0x25U
#define REG_FIFO_STATUS1  0x26U
#define REG_FIFO_STATUS2  0x27U
#define REG_OUT           0x28U
#define REG_FUNC_CFG      0x3FU
#define REG_FIFO_TAG      0x40U
#define REG_BATCH_DEC     0x47U

#define EMB_EN_A         0x04U
#define EMB_STEP_COUNTER 0x28U

#define ODR_MASK     0xF0U
#define ODR_ONE_SHOT 0xF0U

////////////////////////////////////////////////////////////////////////////////
// Fake part
////////////////////////////////////////////////////////////////////////////////

struct fake_part {
  bool dux12;
  bool asleep;
  uint8_t regs[256];
  uint8_t emb[256];
  uint8_t level;
  int16_t next;
  uint64_t ctrl_us;
  uint32_t ctrl_gap_us;
  unsigned int early_ctrl;
  unsigned int bad_int_cfg;
};

static struct fake_part s_du12;
static struct fake_part s_dux12;
static uint64_t s_now_us;
static int s_pad;
static pbl_intc_handler_t s_handler;
static void *s_handler_arg;
static struct pbl_work *s_works[4];

uint64_t pbl_uptime_us(void) {
  return s_now_us;
}

uint64_t pbl_uptime_ms(void) {
  return s_now_us / 1000U;
}

void pbl_sleep_us(uint32_t us) {
  s_now_us += us;
}

void pbl_sleep_ms(uint32_t ms) {
  s_now_us += ms * 1000ULL;
}

void pbl_busy_wait_us(uint32_t us) {
  s_now_us += us;
}

int pbl_gpio_configure(const struct pbl_gpio *gpio, uint32_t flags) {
  return 0;
}

int pbl_gpio_get(const struct pbl_gpio *gpio) {
  return s_pad;
}

int pbl_intc_request(const struct pbl_irq_spec *spec, pbl_intc_handler_t handler, void *arg) {
  s_handler = handler;
  s_handler_arg = arg;
  return 0;
}

int pbl_intc_enable(const struct pbl_irq_spec *spec) {
  return 0;
}

void pbl_work_init(struct pbl_work *work, pbl_work_fn_t fn) {
  *work = (struct pbl_work)PBL_WORK_INITIALIZER(fn);
}

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_works); i++) {
    if (s_works[i] == work) {
      return false;
    }
    if (s_works[i] == nullptr) {
      s_works[i] = work;
      return true;
    }
  }
  pbl_test_assert(false);
  return false;
}

static void prv_run_works(void) {
  while (s_works[0] != nullptr) {
    struct pbl_work *work = s_works[0];

    memmove(&s_works[0], &s_works[1], sizeof(s_works) - sizeof(s_works[0]));
    s_works[PBL_ARRAY_SIZE(s_works) - 1U] = nullptr;
    work->fn(work);
  }
}

static uint32_t prv_odr_us(uint8_t ctrl5) {
  const uint8_t odr = ctrl5 >> 4;

  return (odr >= 5U && odr <= 0xBU) ? 80000U >> (odr - 5U) : 0U;
}

/* Samples hold their number along X, twice that along Y and minus that along Z. */
static void prv_put_sample(uint8_t *raw, int16_t n) {
  pbl_put_le16((uint16_t)n, &raw[0]);
  pbl_put_le16((uint16_t)(2 * n), &raw[2]);
  pbl_put_le16((uint16_t)-n, &raw[4]);
}

static void prv_push(struct fake_part *part, uint8_t num) {
  part->level += num;
  part->next += num;
}

static uint8_t prv_reg_read(struct fake_part *part, uint8_t reg) {
  uint8_t val;

  if (part->dux12 && (part->regs[REG_FUNC_CFG] & 0x80U) != 0U) {
    return part->emb[reg];
  }

  if (reg == REG_FIFO_STATUS1) {
    return (part->level > 0U && part->level >= (part->regs[REG_FIFO_WTM] & 0x7FU)) ? 0x80U : 0U;
  }
  if (reg == REG_FIFO_STATUS2) {
    return part->level;
  }

  val = part->regs[reg];
  if (reg == REG_WAKE_UP_SRC) {
    part->regs[reg] = 0U;
  }

  return val;
}

static void prv_reg_write(struct fake_part *part, uint8_t reg, uint8_t val) {
  const bool sampling = (part->regs[REG_CTRL5] & ODR_MASK) != 0U;

  if (part->dux12 && (part->regs[REG_FUNC_CFG] & 0x80U) != 0U && reg != REG_FUNC_CFG) {
    part->emb[reg] = val;
    return;
  }

  if (reg == REG_CTRL5 || reg == REG_FIFO_CTRL) {
    part->early_ctrl += (s_now_us - part->ctrl_us < part->ctrl_gap_us) ? 1U : 0U;
    part->ctrl_us = s_now_us;
    part->ctrl_gap_us = PBL_MAX(prv_odr_us(part->regs[REG_CTRL5]), 1600U);
    if (reg == REG_CTRL5) {
      part->ctrl_gap_us = PBL_MAX(part->ctrl_gap_us, prv_odr_us(val));
    } else if ((val & 0x7U) == 0U) {
      part->level = 0U;
    }
  }

  if (reg == REG_INTERRUPT_CFG) {
    part->bad_int_cfg += sampling ? 1U : 0U;
  }

  if (reg == REG_CTRL1 && (val & 0x20U) != 0U) {
    val = 0x10U;
  }

  if (reg == REG_CTRL4 && (val & 0x02U) != 0U) {
    pbl_test_assert_eq(part->regs[REG_CTRL5] & ODR_MASK, ODR_ONE_SHOT);
    val &= (uint8_t)~0x02U;
    prv_put_sample(&part->regs[REG_OUT], 100);
    part->regs[REG_STATUS] = 1U;
  }

  part->regs[reg] = val;
}

static void prv_read_fifo(struct fake_part *part, uint8_t *buf, uint32_t len) {
  const uint32_t stride = part->dux12 ? 7U : 6U;

  pbl_test_assert_eq(len % stride, 0);
  pbl_test_assert(len / stride <= part->level);

  for (uint32_t off = 0U; off < len; off += stride) {
    if (part->dux12) {
      buf[off] = 0x02U << 3;
    }
    prv_put_sample(&buf[off + stride - 6U], (int16_t)(part->next - part->level + 1));
    part->level--;
  }
}

int pbl_i2c_transfer(const struct pbl_i2c_dev *dev, struct pbl_i2c_msg *msgs, uint8_t num_msgs) {
  struct fake_part *part = (dev->addr == 0x18U) ? &s_du12 : &s_dux12;
  uint8_t reg = msgs[0].buf[0];

  if (part->asleep) {
    part->asleep = false;
    return -ENXIO;
  }

  if (num_msgs == 1U) {
    for (uint32_t i = 1U; i < msgs[0].len; i++) {
      prv_reg_write(part, reg++, msgs[0].buf[i]);
    }
    return 0;
  }

  if (reg == (part->dux12 ? REG_FIFO_TAG : REG_OUT) && part->level > 0U) {
    prv_read_fifo(part, msgs[1].buf, msgs[1].len);
    return 0;
  }

  for (uint32_t i = 0U; i < msgs[1].len; i++) {
    msgs[1].buf[i] = prv_reg_read(part, reg++);
  }

  return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Devices and listener
////////////////////////////////////////////////////////////////////////////////

static const struct pbl_intc s_intc;
static struct pbl_device_state s_bus_state;
static const struct pbl_i2c_bus s_bus = {.dev = {.state = &s_bus_state}};

PBL_LIS2DU12_DEFINE(s_du12_dev, &s_bus, 0x18, PBL_SENSOR_MOUNT_IDENTITY,
                    .int1 = PBL_IRQ_SPEC(&s_intc, 0, PBL_IRQ_TYPE_EDGE_RISING));
PBL_LIS2DUX12_DEFINE(s_dux12_dev, &s_bus, 0x19, PBL_SENSOR_MOUNT_IDENTITY,
                     .int1 = PBL_IRQ_SPEC(&s_intc, 1, PBL_IRQ_TYPE_EDGE_RISING));

static int s_frames;
static int16_t s_first;
static int16_t s_last;
static uint32_t s_interval_us;
static uint64_t s_batch_us;
static int s_events;
static struct pbl_sensor_event s_event;

static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  const uint16_t num = pbl_sensor_num_frames(batch, PBL_SENSOR_ACCEL);
  int32_t raw[3];

  pbl_test_assert_eq(pbl_sensor_decode_raw(batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 0U, 1U, raw),
                     3);
  if (s_frames == 0) {
    s_first = (int16_t)raw[0];
  }
  pbl_test_assert_eq(
      pbl_sensor_decode_raw(batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), num - 1U, 1U, raw), 3);
  pbl_test_assert_eq(raw[1], 2 * raw[0]);
  pbl_test_assert_eq(raw[2], -raw[0]);
  s_last = (int16_t)raw[0];
  s_frames += num;
  s_interval_us = batch->interval_us;
  s_batch_us = batch->timestamp_us;
}

static void prv_event(const struct pbl_sensor *sensor, const struct pbl_sensor_event *event,
                      void *user_data) {
  s_events++;
  s_event = *event;
}

static const struct pbl_sensor_listener s_listener = {.batch = prv_batch, .event = prv_event};

static int32_t prv_set(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                       enum pbl_sensor_attr attr, int32_t val) {
  pbl_test_assert_eq(pbl_sensor_attr_set(sensor, PBL_SENSOR_SPEC(type), attr, &val), 0);
  return val;
}

static void prv_stream(const struct pbl_sensor *sensor, int32_t mhz, int32_t latency_us) {
  pbl_test_assert_eq(prv_set(sensor, PBL_SENSOR_ACCEL, PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, mhz),
                     mhz);
  pbl_test_assert_eq(prv_set(sensor, PBL_SENSOR_ACCEL, PBL_SENSOR_ATTR_REPORT_LATENCY, latency_us),
                     latency_us);
}

static int32_t prv_steps(void) {
  int32_t steps;

  pbl_test_assert_eq(
      pbl_sensor_read(&s_dux12_dev, PBL_SENSOR_SPEC(PBL_SENSOR_STEPS), 1U, &steps, nullptr), 0);
  return steps;
}

/* A rising edge of INT1, which stays asserted as the part would until it is serviced. */
static void prv_int1(void) {
  s_handler(s_handler_arg);
  prv_run_works();
}

static void prv_part_init(struct fake_part *part, bool dux12) {
  *part = (struct fake_part){.dux12 = dux12, .asleep = dux12};
  part->regs[dux12 ? 0x0FU : 0x43U] = dux12 ? 0x47U : 0x45U;
}

static void prv_dev_init(const struct pbl_sensor *sensor) {
  const struct pbl_lis2dux12 *dev = PBL_CONTAINER_OF(sensor, const struct pbl_lis2dux12, sensor);

  *dev->state = (struct pbl_lis2dux12_state){0};
  sensor->dev.state->status = PBL_DEVICE_UNINIT;
  pbl_test_assert_eq(pbl_device_init(&sensor->dev), 0);
  pbl_test_assert_eq(pbl_sensor_set_listener(sensor, &s_listener), 0);
}

PBL_TEST_SETUP(lis2dux12) {
  s_now_us = 1000000U;
  s_pad = 0;
  memset(s_works, 0, sizeof(s_works));
  prv_part_init(&s_du12, false);
  prv_part_init(&s_dux12, true);
  s_frames = 0;
  s_events = 0;
}

PBL_TEST_TEARDOWN(lis2dux12) {
  prv_run_works();
  pbl_test_assert_eq(s_du12.early_ctrl, 0);
  pbl_test_assert_eq(s_dux12.early_ctrl, 0);
  pbl_test_assert_eq(s_du12.bad_int_cfg, 0);
  pbl_test_assert_eq(s_dux12.bad_int_cfg, 0);
  (void)pbl_sensor_set_event(&s_du12_dev, PBL_SENSOR_EVENT_SHAKE, false);
  (void)pbl_sensor_set_event(&s_dux12_dev, PBL_SENSOR_EVENT_SHAKE, false);
  fake_mutex_reset(true /* assert_all_unlocked */);
  fake_work_cleanup();
}

////////////////////////////////////////////////////////////////////////////////
// Tests
////////////////////////////////////////////////////////////////////////////////

PBL_TEST(lis2dux12, idle_read_takes_one_sample_and_powers_down) {
  const struct pbl_sensor *const devs[] = {&s_du12_dev, &s_dux12_dev};
  const struct fake_part *const parts[] = {&s_du12, &s_dux12};

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(devs); i++) {
    int32_t mm_s2[3];

    prv_dev_init(devs[i]);
    pbl_test_assert_eq(
        pbl_sensor_read(devs[i], PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000U, mm_s2, nullptr), 0);
    /* 100 LSB of 0.061 mg. */
    pbl_test_assert_eq(mm_s2[0], 60);
    pbl_test_assert_eq(mm_s2[1], 120);
    pbl_test_assert_eq(mm_s2[2], -60);
    pbl_test_assert_eq(parts[i]->regs[REG_CTRL5] & ODR_MASK, 0);
  }
}

PBL_TEST(lis2dux12, unexpected_id_fails) {
  s_du12.regs[0x43] = 0x44U;
  s_du12_dev.dev.state->status = PBL_DEVICE_UNINIT;
  pbl_test_assert_eq(pbl_device_init(&s_du12_dev.dev), -ENODEV);
}

PBL_TEST(lis2dux12, streams_the_fifo) {
  const struct pbl_sensor *const devs[] = {&s_du12_dev, &s_dux12_dev};
  struct fake_part *const parts[] = {&s_du12, &s_dux12};

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(devs); i++) {
    prv_dev_init(devs[i]);
    prv_stream(devs[i], 50000, 200000);
    pbl_test_assert_eq(parts[i]->regs[REG_FIFO_WTM] & 0x7FU, 10);
    pbl_test_assert_eq(parts[i]->regs[REG_CTRL2], 0x20);

    s_frames = 0;
    s_now_us += 200000U;
    prv_push(parts[i], 11U);
    prv_int1();
    pbl_test_assert_eq(s_frames, 11);
    pbl_test_assert_eq(s_first, 1);
    pbl_test_assert_eq(s_last, 11);
    pbl_test_assert_eq(s_interval_us, 20000);
    /* The interrupt came with the tenth sample. */
    pbl_test_assert_eq(s_batch_us, s_now_us + 20000U);

    prv_push(parts[i], 3U);
    pbl_test_assert_eq(pbl_sensor_flush(devs[i]), 0);
    prv_run_works();
    pbl_test_assert_eq(s_frames, 14);
    pbl_test_assert_eq(s_last, 14);
  }
}

PBL_TEST(lis2dux12, rechecks_int1_while_asserted) {
  prv_dev_init(&s_du12_dev);
  prv_stream(&s_du12_dev, 50000, 200000);

  prv_push(&s_du12, 10U);
  s_pad = 1;
  prv_int1();
  pbl_test_assert_eq(s_frames, 10);

  /* Reached again before INT1 was released: no edge. */
  prv_push(&s_du12, 10U);
  s_pad = 0;
  fake_work_fire(fake_work_get_next());
  prv_run_works();
  pbl_test_assert_eq(s_frames, 20);
  pbl_test_assert(fake_work_get_next() == nullptr);
}

PBL_TEST(lis2dux12, rate_and_range_changes_report_old_samples) {
  prv_dev_init(&s_dux12_dev);
  prv_stream(&s_dux12_dev, 800000, 100000);

  prv_push(&s_dux12, 5U);
  pbl_test_assert_eq(prv_set(&s_dux12_dev, PBL_SENSOR_ACCEL, PBL_SENSOR_ATTR_RANGE, 50000), 78453);
  prv_run_works();
  pbl_test_assert_eq(s_frames, 5);
  pbl_test_assert_eq(s_dux12.regs[REG_CTRL5] & 0x03U, 2);

  prv_push(&s_dux12, 2U);
  pbl_test_assert_eq(
      prv_set(&s_dux12_dev, PBL_SENSOR_ACCEL, PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, 13000), 25000);
  prv_run_works();
  pbl_test_assert_eq(s_frames, 7);

  /* The latency requested is kept: 100 ms, the closest being 3 frames. */
  pbl_test_assert_eq(s_dux12.regs[REG_FIFO_WTM], 0x80 | 3);
}

PBL_TEST(lis2dux12, shake_is_reported_once_settled) {
  prv_dev_init(&s_du12_dev);
  pbl_test_assert_eq(pbl_sensor_set_event(&s_du12_dev, PBL_SENSOR_EVENT_SHAKE, true), 0);
  pbl_test_assert_eq(s_du12.regs[REG_CTRL5] & ODR_MASK, 0x50);
  pbl_test_assert_eq(s_du12.regs[REG_MD1_CFG], 0x20);
  prv_put_sample(&s_du12.regs[REG_OUT], -500);

  s_du12.regs[REG_WAKE_UP_SRC] = 0x0AU;
  prv_int1();
  pbl_test_assert_eq(s_events, 0);

  s_now_us += 1000000U;
  s_du12.regs[REG_WAKE_UP_SRC] = 0x0AU;
  prv_int1();
  pbl_test_assert_eq(s_events, 1);
  pbl_test_assert_eq(s_event.mod, PBL_SENSOR_MOD_Y);
  pbl_test_assert_eq(s_event.direction, -1);
}

PBL_TEST(lis2dux12, shake_threshold_follows_the_range) {
  int32_t mm_s2 = 2000;

  prv_dev_init(&s_du12_dev);
  /* Steps of 2 g / 64, 306.458 mm/s2, then of 8 g / 64. */
  pbl_test_assert_eq(pbl_sensor_event_attr_set(&s_du12_dev, PBL_SENSOR_EVENT_SHAKE,
                                               PBL_SENSOR_EVENT_ATTR_THRESHOLD, &mm_s2),
                     0);
  pbl_test_assert_eq(mm_s2, 2145);
  pbl_test_assert_eq(s_du12.regs[REG_WAKE_UP_THS], 7);
  (void)prv_set(&s_du12_dev, PBL_SENSOR_ACCEL, PBL_SENSOR_ATTR_RANGE, 78453);
  pbl_test_assert_eq(s_du12.regs[REG_WAKE_UP_THS], 2);
}

PBL_TEST(lis2dux12, steps_accumulate_past_the_counter) {
  prv_dev_init(&s_dux12_dev);
  pbl_test_assert_eq(prv_steps(), 0);

  /* Left from before: not counted. */
  pbl_put_le16(65000U, &s_dux12.emb[EMB_STEP_COUNTER]);
  pbl_test_assert_eq(prv_set(&s_dux12_dev, PBL_SENSOR_STEPS, PBL_SENSOR_ATTR_ENABLE, 1), 1);
  pbl_test_assert_eq(s_dux12.emb[EMB_EN_A], 0x08);
  pbl_test_assert_eq(s_dux12.regs[REG_CTRL5] & ODR_MASK, 0x60);
  pbl_test_assert_eq(prv_steps(), 0);

  pbl_put_le16(65500U, &s_dux12.emb[EMB_STEP_COUNTER]);
  pbl_test_assert_eq(prv_steps(), 500);
  pbl_put_le16(464U, &s_dux12.emb[EMB_STEP_COUNTER]);
  pbl_test_assert_eq(prv_steps(), 1000);

  /* What was counted up to disabling it stays. */
  pbl_put_le16(470U, &s_dux12.emb[EMB_STEP_COUNTER]);
  pbl_test_assert_eq(prv_set(&s_dux12_dev, PBL_SENSOR_STEPS, PBL_SENSOR_ATTR_ENABLE, 0), 0);
  pbl_test_assert_eq(s_dux12.regs[REG_CTRL5] & ODR_MASK, 0);
  pbl_put_le16(0U, &s_dux12.emb[EMB_STEP_COUNTER]);
  pbl_test_assert_eq(prv_steps(), 1006);
  pbl_test_assert_eq(s_dux12.regs[REG_FUNC_CFG], 0);
}

PBL_TEST(lis2dux12, steps_leave_the_sampling_frequency) {
  prv_dev_init(&s_dux12_dev);
  prv_stream(&s_dux12_dev, 12500, 400000);
  (void)prv_set(&s_dux12_dev, PBL_SENSOR_STEPS, PBL_SENSOR_ATTR_ENABLE, 1);

  /* Sampling at 25 Hz, every other sample queued. */
  pbl_test_assert_eq(s_dux12.regs[REG_CTRL5] & ODR_MASK, 0x60);
  pbl_test_assert_eq(s_dux12.regs[REG_BATCH_DEC], 1);
  pbl_test_assert_eq(s_dux12.regs[REG_FIFO_WTM], 0x80 | 5);

  prv_push(&s_dux12, 5U);
  prv_int1();
  pbl_test_assert_eq(s_frames, 5);
  pbl_test_assert_eq(s_interval_us, 80000);

  prv_stream(&s_dux12_dev, 25000, 400000);
  pbl_test_assert_eq(s_dux12.regs[REG_BATCH_DEC], 0);
  pbl_test_assert_eq(s_dux12.regs[REG_FIFO_WTM], 0x80 | 10);
}

PBL_TEST(lis2dux12, only_the_lis2dux12_counts_steps) {
  int32_t val = 1;

  prv_dev_init(&s_du12_dev);
  pbl_test_assert(!pbl_sensor_has_type(&s_du12_dev, PBL_SENSOR_STEPS));
  pbl_test_assert_eq(pbl_sensor_attr_set(&s_du12_dev, PBL_SENSOR_SPEC(PBL_SENSOR_STEPS),
                                         PBL_SENSOR_ATTR_ENABLE, &val),
                     -ENOTSUP);
}
