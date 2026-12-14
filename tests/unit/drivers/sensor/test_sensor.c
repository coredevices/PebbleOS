/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#include <fake_mutex.h>
#include <pbl_test.h>

struct pbl_workq pbl_sys_workq_high;
static struct pbl_work *s_work;

void pbl_work_init(struct pbl_work *work, pbl_work_fn_t fn) {
  *work = (struct pbl_work)PBL_WORK_INITIALIZER(fn);
}

bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  bool queued = s_work == nullptr;

  s_work = work;
  return queued;
}

static void prv_run_work(void) {
  struct pbl_work *work = s_work;

  s_work = nullptr;
  if (work != nullptr) {
    work->fn(work);
  }
}

/* Frame: accel X, Y, Z as S16 LE in mm/s2, then temperature as U16 BE in 1/4 C, offset by -10 C. */
static const struct pbl_sensor_chan s_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 1000, 1, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 1000, 1, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 1000, 1, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 6, PBL_SENSOR_FMT_U16_BE, 250, 1, -3,
                  -10000),
};

#define FRAME_SIZE 8U

static int16_t s_xyz[3];
static uint16_t s_temp_raw;
static int s_set_event_calls;

static void prv_put_frame(uint8_t *frame, int16_t x, int16_t y, int16_t z, uint16_t temp) {
  pbl_put_le16((uint16_t)x, &frame[0]);
  pbl_put_le16((uint16_t)y, &frame[2]);
  pbl_put_le16((uint16_t)z, &frame[4]);
  frame[6] = (uint8_t)(temp >> 8);
  frame[7] = (uint8_t)temp;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  prv_put_frame(frame->data, s_xyz[0], s_xyz[1], s_xyz[2], s_temp_raw);
  frame->chans = s_chans;
  frame->num_chans = PBL_ARRAY_SIZE(s_chans);
  frame->timestamp_us = 1234U;
  return 0;
}

static int prv_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  s_set_event_calls++;
  return 0;
}

static struct pbl_sensor_chan_spec s_attr_spec;

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  s_attr_spec = spec;
  return 0;
}

/* Thresholds in steps of 100 mm/s2. */
static int32_t s_threshold;

static int prv_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  s_threshold = (*val + 50) / 100 * 100;
  *val = s_threshold;
  return 0;
}

static int prv_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  *val = s_threshold;
  return 0;
}

static int s_buf_ready_calls;
static int s_flush_calls;
static const int32_t s_rates[] = {12500, 25000};

static int prv_flush(const struct pbl_sensor *sensor) {
  s_flush_calls++;
  return 0;
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  if (attr != PBL_SENSOR_ATTR_SAMPLING_FREQUENCY) {
    return -ENOTSUP;
  }

  *avail = (struct pbl_sensor_attr_avail){
    .kind = PBL_SENSOR_AVAIL_LIST,
    .num = PBL_ARRAY_SIZE(s_rates),
    .vals = s_rates,
  };

  return 0;
}

static void prv_buf_ready(const struct pbl_sensor *sensor) {
  s_buf_ready_calls++;
}

static const struct pbl_sensor_ops s_ops = {
  .read = prv_read,
  .attr_set = prv_attr_set,
  .set_event = prv_set_event,
  .event_attr_set = prv_event_attr_set,
  .event_attr_get = prv_event_attr_get,
  .buf_ready = prv_buf_ready,
  .flush = prv_flush,
  .attr_get_avail = prv_attr_get_avail,
};

/* Watch X is sensor -Y, watch Y is sensor X, watch Z is sensor Z. */
PBL_SENSOR_STREAM_STATE_DEFINE(s_fake, 2, 4U * FRAME_SIZE);
static const struct pbl_sensor s_fake =
    PBL_SENSOR_INIT(s_fake, "fake", nullptr, &s_ops, s_chans, PBL_BIT(PBL_SENSOR_EVENT_SHAKE),
                    PBL_SENSOR_MOUNT_MATRIX(0, -1, 0, 1, 0, 0, 0, 0, 1));
PBL_DEVICE_REGISTER(s_fake, &s_fake.dev);

/* Scales the tests read at: um/s2 and m°C. */
#define UM    1000000U
#define MILLI 1000U

static int s_batches;
static int32_t s_decoded[12];
static int s_decoded_n;
static bool s_hold;
static struct pbl_sensor_batch s_held[3];
static int s_num_held;
static struct pbl_sensor_event s_event;
static int s_events;

static bool s_locked_in_listener;

static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  s_batches++;
  s_locked_in_listener = pbl_mutex_is_owner(&sensor->state->lock);
  s_decoded_n = pbl_sensor_decode(sensor, batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), UM, 0U,
                                  batch->num_frames, s_decoded);
  if (s_hold) {
    s_held[s_num_held++] = *batch;
    pbl_sensor_hold(sensor, batch);
  }
}

static void prv_event(const struct pbl_sensor *sensor, const struct pbl_sensor_event *event,
                      void *user_data) {
  s_events++;
  s_event = *event;
}

static const struct pbl_sensor_listener s_listener = {.batch = prv_batch, .event = prv_event};

static uint8_t s_frames[4U * FRAME_SIZE];

static void prv_report_frames(int n, bool defer) {
  uint8_t *data = pbl_sensor_buf_alloc(&s_fake, nullptr);

  pbl_test_assert(data != nullptr);
  for (int i = 0; i < n; i++) {
    prv_put_frame(&data[i * FRAME_SIZE], (int16_t)(i + 1), (int16_t)(10 * (i + 1)), 100, 0);
  }
  memcpy(s_frames, data, (size_t)n * FRAME_SIZE);

  const struct pbl_sensor_batch batch = {
    .data = data,
    .chans = s_chans,
    .num_chans = PBL_ARRAY_SIZE(s_chans),
    .stride = FRAME_SIZE,
    .num_frames = (uint16_t)n,
    .timestamp_us = 100000U,
    .interval_us = 10000U,
  };

  pbl_sensor_report(&s_fake, &batch);
  if (!defer) {
    prv_run_work();
  }
}

PBL_TEST_SETUP(sensor) {
  pbl_test_assert_eq(pbl_device_init(&s_fake.dev), 0);
  /* Tests leave buffers allocated, held and queued. */
  memset(s_fake_sensor_bufs, 0, sizeof(s_fake_sensor_bufs));
  s_fake_sensor_state.starved = false;
  s_fake_sensor_state.evq_num = 0U;
  s_fake_sensor_state.listener = nullptr;
  pbl_test_assert_eq(pbl_sensor_set_listener(&s_fake, &s_listener), 0);
  s_xyz[0] = s_xyz[1] = s_xyz[2] = 0;
  s_temp_raw = 0U;
  s_batches = 0;
  s_decoded_n = 0;
  s_hold = false;
  s_num_held = 0;
  s_events = 0;
  s_set_event_calls = 0;
  s_buf_ready_calls = 0;
  s_flush_calls = 0;
  s_locked_in_listener = true;
  s_work = nullptr;
}

PBL_TEST_TEARDOWN(sensor) {
  (void)pbl_sensor_set_event(&s_fake, PBL_SENSOR_EVENT_SHAKE, false);
  (void)pbl_sensor_set_listener(&s_fake, nullptr);
  prv_run_work();
  fake_mutex_reset(true /* assert_all_unlocked */);
}

PBL_TEST(sensor, read_scales_scalars) {
  int32_t mc;
  uint64_t ts;

  s_temp_raw = 0x0100U;
  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), MILLI, &mc, &ts),
                     0);
  pbl_test_assert_eq(mc, 256 * 250 - 10000);
  pbl_test_assert_eq(ts, 1234);
}

PBL_TEST(sensor, raw_reads_skip_scale_and_mount) {
  int32_t raw[3];
  uint64_t ts;

  s_temp_raw = 0x0100U;
  s_xyz[0] = 1;
  s_xyz[1] = 2;
  s_xyz[2] = 3;
  pbl_test_assert_eq(pbl_sensor_read_raw(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), raw, &ts), 0);
  pbl_test_assert_eq(raw[0], 0x0100);
  pbl_test_assert_eq(ts, 1234);
  pbl_test_assert_eq(pbl_sensor_read_raw(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), raw, nullptr),
                     0);
  pbl_test_assert_eq(raw[0], 1);
  pbl_test_assert_eq(raw[1], 2);
  pbl_test_assert_eq(raw[2], 3);
  pbl_test_assert_eq(
      pbl_sensor_read_raw(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_PRESSURE), raw, nullptr), -ENOTSUP);
}

PBL_TEST(sensor, read_applies_mount) {
  int32_t xyz[3];

  s_xyz[0] = 1;
  s_xyz[1] = 2;
  s_xyz[2] = 3;
  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), UM, xyz, nullptr),
                     0);
  pbl_test_assert_eq(xyz[0], -2000);
  pbl_test_assert_eq(xyz[1], 1000);
  pbl_test_assert_eq(xyz[2], 3000);
}

PBL_TEST(sensor, read_selects_one_axis) {
  int32_t val;

  s_xyz[0] = 1;
  s_xyz[1] = 2;
  s_xyz[2] = 3;
  pbl_test_assert_eq(pbl_sensor_num_values(PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X)), 1);
  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X),
                                     UM, &val, nullptr),
                     0);
  pbl_test_assert_eq(val, -2000);
  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y),
                                     UM, &val, nullptr),
                     0);
  pbl_test_assert_eq(val, 1000);
  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z),
                                     UM, &val, nullptr),
                     0);
  pbl_test_assert_eq(val, 3000);
  pbl_test_assert_eq(
      pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_TEMP_OBJECT), UM,
                      &val, nullptr),
      -ENOTSUP);
}

PBL_TEST(sensor, decode_selects_modifier) {
  static const struct pbl_sensor_chan chans[] = {
    PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_TEMP_AMBIENT, 0, PBL_SENSOR_FMT_S16_LE, 10, 1,
                    -3, 0),
    PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_TEMP_OBJECT, 2, PBL_SENSOR_FMT_S16_LE, 10, 1,
                    -3, 0),
  };
  uint8_t data[8];
  const struct pbl_sensor_batch batch = {
    .data = data,
    .chans = chans,
    .num_chans = PBL_ARRAY_SIZE(chans),
    .stride = 4U,
    .num_frames = 2U,
  };
  int32_t out[2];

  pbl_put_le16(2500U, &data[0]);
  pbl_put_le16(3600U, &data[2]);
  pbl_put_le16(2510U, &data[4]);
  pbl_put_le16(3700U, &data[6]);

  pbl_test_assert_eq(
      pbl_sensor_decode(&s_fake, &batch,
                        PBL_SENSOR_SPEC(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_TEMP_AMBIENT), MILLI, 0U,
                        2U, out),
      1);
  pbl_test_assert_eq(out[0], 25000);
  pbl_test_assert_eq(out[1], 25100);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch,
                                       PBL_SENSOR_SPEC(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_TEMP_OBJECT),
                                       MILLI, 1U, 1U, out),
                     1);
  pbl_test_assert_eq(out[0], 37000);
  pbl_test_assert_eq(
      pbl_sensor_decode(&s_fake, &batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE),
                        MILLI, 0U, 1U, out),
      -ENOENT);
}

PBL_TEST(sensor, read_scales_to_the_requested_unit) {
  int32_t xyz[3];
  int32_t val;

  /* Sensor X and Y at 1.5 m/s2: device X is -1.5 m/s2, device Y 1.5 m/s2. */
  s_xyz[0] = 1500;
  s_xyz[1] = 1500;
  s_xyz[2] = 2;
  pbl_test_assert_eq(
      pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000U, xyz, nullptr), 0);
  pbl_test_assert_eq(xyz[0], -1500);
  pbl_test_assert_eq(xyz[1], 1500);
  pbl_test_assert_eq(xyz[2], 2);
  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1U, xyz, nullptr),
                     0);
  pbl_test_assert_eq(xyz[0], -2);
  pbl_test_assert_eq(xyz[1], 2);
  pbl_test_assert_eq(xyz[2], 0);

  /* 54 C: in C, and saturating in nC. */
  s_temp_raw = 0x0100U;
  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), 1U, &val, nullptr),
                     0);
  pbl_test_assert_eq(val, 54);
  pbl_test_assert_eq(
      pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), 1000000000U, &val, nullptr),
      -ERANGE);
  pbl_test_assert_eq(val, INT32_MAX);

  pbl_test_assert_eq(pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), 3U, &val, nullptr),
                     -EINVAL);
}

PBL_TEST(sensor, raw_then_convert_then_mount_equals_decode) {
  int32_t raw[6];
  int32_t out[6];
  int32_t decoded[6];
  int32_t t;

  prv_report_frames(2, false);
  pbl_test_assert_eq(s_decoded_n, 3);

  const struct pbl_sensor_batch batch = {
    .data = s_frames,
    .chans = s_chans,
    .num_chans = PBL_ARRAY_SIZE(s_chans),
    .stride = FRAME_SIZE,
    .num_frames = 2U,
  };

  /* Raw values in the sensor frame, as the hardware gave them. */
  pbl_test_assert_eq(pbl_sensor_decode_raw(&batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 0U, 2U, raw),
                     3);
  pbl_test_assert_eq(raw[0], 1);
  pbl_test_assert_eq(raw[1], 10);
  pbl_test_assert_eq(raw[3], 2);

  pbl_test_assert_eq(
      pbl_sensor_convert(&batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000U, 2U, raw, out), 3);
  pbl_test_assert_eq(out[0], 1);
  pbl_test_assert_eq(out[1], 10);
  pbl_sensor_mount_apply(&s_fake, 2U, out);

  pbl_test_assert_eq(
      pbl_sensor_decode(&s_fake, &batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000U, 0U, 2U, decoded),
      3);
  pbl_test_assert_mem_eq(out, decoded, sizeof(decoded));

  /* A single raw axis is the sensor's own. */
  pbl_test_assert_eq(pbl_sensor_decode_raw(
                         &batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y), 1U, 1U, raw),
                     1);
  pbl_test_assert_eq(raw[0], 20);

  /* Scalars convert with their bias: 0 raw is -10 C. */
  pbl_test_assert_eq(pbl_sensor_decode_raw(&batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), 0U, 1U, &t),
                     1);
  pbl_test_assert_eq(t, 0);
  pbl_test_assert_eq(pbl_sensor_convert(&batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), 1U, 1U, &t, &t),
                     1);
  pbl_test_assert_eq(t, -10);
}

PBL_TEST(sensor, mount_matrix_is_published) {
  int8_t m[3][3];

  pbl_sensor_get_mount_matrix(&s_fake, m);
  pbl_test_assert_eq(m[0][0], 0);
  pbl_test_assert_eq(m[0][1], -1);
  pbl_test_assert_eq(m[0][2], 0);
  pbl_test_assert_eq(m[1][0], 1);
  pbl_test_assert_eq(m[1][1], 0);
  pbl_test_assert_eq(m[2][2], 1);
}

PBL_TEST(sensor, index_selects_among_same_channels) {
  static const struct pbl_sensor_chan chans[] = {
    PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S16_LE, 1, 1, -3, 0),
    PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 2, PBL_SENSOR_FMT_S16_LE, 1, 1, -3, 0,
                    .idx = 1),
  };
  uint8_t data[4];
  const struct pbl_sensor_batch batch = {
    .data = data,
    .chans = chans,
    .num_chans = PBL_ARRAY_SIZE(chans),
    .stride = 4U,
    .num_frames = 1U,
  };
  int32_t out;

  pbl_put_le16(20000U, &data[0]);
  pbl_put_le16(30000U, &data[2]);
  pbl_test_assert_eq(
      pbl_sensor_decode(&s_fake, &batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), MILLI, 0U, 1U, &out), 1);
  pbl_test_assert_eq(out, 20000);
  pbl_test_assert_eq(
      pbl_sensor_decode(&s_fake, &batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 1),
                        MILLI, 0U, 1U, &out),
      1);
  pbl_test_assert_eq(out, 30000);
}

PBL_TEST(sensor, exponent_sets_the_resolution_of_scale_and_bias) {
  /* Quarters of a degree from 25 °C; then a value in GPa-like steps that cannot fit at 10^-9. */
  static const struct pbl_sensor_chan chans[] = {
    PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S16_LE, 1, 4, 0, 25),
    PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 2, PBL_SENSOR_FMT_S16_LE, 1, 1, 9, 0,
                    .idx = 1),
  };
  uint8_t data[4];
  const struct pbl_sensor_batch batch = {
    .data = data,
    .chans = chans,
    .num_chans = PBL_ARRAY_SIZE(chans),
    .stride = 4U,
    .num_frames = 1U,
  };
  const struct pbl_sensor_chan_spec big = PBL_SENSOR_SPEC(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 1);
  int32_t out;

  pbl_put_le16(10U, &data[0]);
  pbl_test_assert_eq(
      pbl_sensor_decode(&s_fake, &batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), MILLI, 0U, 1U, &out), 1);
  pbl_test_assert_eq(out, 27500);
  pbl_test_assert_eq(
      pbl_sensor_decode(&s_fake, &batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), 1U, 0U, 1U, &out), 1);
  pbl_test_assert_eq(out, 28);

  pbl_put_le16(2U, &data[2]);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, big, 1U, 0U, 1U, &out), 1);
  pbl_test_assert_eq(out, 2000000000);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, big, MILLI, 0U, 1U, &out), -ERANGE);
  pbl_test_assert_eq(out, INT32_MAX);
  pbl_put_le16((uint16_t)-3, &data[2]);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, big, 1000000000U, 0U, 1U, &out), -ERANGE);
  pbl_test_assert_eq(out, INT32_MIN);
}

PBL_TEST(sensor, unmeasured_types_are_not_supported) {
  int32_t xyz[3];
  int32_t val = 0;

  pbl_test_assert_eq(
      pbl_sensor_read(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ANGL_VEL), UM, xyz, nullptr), -ENOTSUP);
  pbl_test_assert_eq(pbl_sensor_attr_set(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ANGL_VEL),
                                         PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &val),
                     -ENOTSUP);
  pbl_test_assert_eq(pbl_sensor_attr_get(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                         PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &val),
                     -ENOTSUP);
  pbl_test_assert_eq(pbl_sensor_set_event(&s_fake, PBL_SENSOR_EVENT_DOUBLE_TAP, true), -ENOTSUP);
}

PBL_TEST(sensor, attributes_take_a_channel) {
  int32_t val = 1;

  pbl_test_assert_eq(pbl_sensor_attr_set(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP, 0, 1),
                                         PBL_SENSOR_ATTR_ENABLE, &val),
                     0);
  pbl_test_assert_eq(s_attr_spec.type, PBL_SENSOR_TEMP);
  pbl_test_assert_eq(s_attr_spec.idx, 1);
}

PBL_TEST(sensor, batch_max_is_read_only) {
  int32_t val = 1;

  pbl_test_assert_eq(pbl_sensor_attr_set(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                         PBL_SENSOR_ATTR_BATCH_MAX, &val),
                     -EACCES);
}

static int s_saturated;

/* One S32 channel per frame, read at @p scale. */
static int32_t prv_decode_one(const struct pbl_sensor_chan *chan, int32_t raw, uint32_t scale) {
  uint8_t data[4];
  const struct pbl_sensor_batch batch = {
    .data = data,
    .chans = chan,
    .num_chans = 1U,
    .stride = 4U,
    .num_frames = 1U,
  };
  int32_t out = 0;

  pbl_put_le32((uint32_t)raw, data);
  s_saturated =
      pbl_sensor_decode(&s_fake, &batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP), scale, 0U, 1U, &out);
  pbl_test_assert(s_saturated == 1 || s_saturated == -ERANGE);
  s_saturated = (s_saturated == -ERANGE);

  return out;
}

PBL_TEST(sensor, values_round_to_the_nearest_away_from_zero) {
  /* Quarters of a degree. */
  static const struct pbl_sensor_chan chan =
      PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S32_LE, 1, 4, 0, 0);

  pbl_test_assert_eq(prv_decode_one(&chan, 1, 1U), 0);
  pbl_test_assert_eq(prv_decode_one(&chan, 2, 1U), 1);
  pbl_test_assert_eq(prv_decode_one(&chan, -1, 1U), 0);
  pbl_test_assert_eq(prv_decode_one(&chan, -2, 1U), -1);
  pbl_test_assert_eq(prv_decode_one(&chan, -3, 1U), -1);
  pbl_test_assert_eq(prv_decode_one(&chan, -1, MILLI), -250);

  /* Scaling up, the remainder rounds the same way: 2.5 and 7.5 tenths. */
  pbl_test_assert_eq(prv_decode_one(&chan, 1, 10U), 3);
  pbl_test_assert_eq(prv_decode_one(&chan, -1, 10U), -3);
  pbl_test_assert_eq(prv_decode_one(&chan, -3, 10U), -8);
  pbl_test_assert_eq(prv_decode_one(&chan, -7, 10U), -18);
}

PBL_TEST(sensor, values_saturate_scaling_down) {
  /* Thousands of degrees, described in millidegrees. */
  static const struct pbl_sensor_chan chan = PBL_SENSOR_CHAN(
      PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S32_LE, 1000000, 1, -3, 0);

  pbl_test_assert_eq(prv_decode_one(&chan, 2000000, 1U), 2000000000);
  pbl_test_assert(!s_saturated);
  pbl_test_assert_eq(prv_decode_one(&chan, 3000000, 1U), INT32_MAX);
  pbl_test_assert(s_saturated);
  pbl_test_assert_eq(prv_decode_one(&chan, -3000000, 1U), INT32_MIN);
  pbl_test_assert_eq(prv_decode_one(&chan, INT32_MIN, 1U), INT32_MIN);
}

PBL_TEST(sensor, small_values_scale_up_past_the_largest_multiplier) {
  /* Thirds of a thousandth of a degree, described in thousands of degrees. */
  static const struct pbl_sensor_chan chan = PBL_SENSOR_CHAN(
      PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S32_LE, 1, 3000000, 3, 0);

  pbl_test_assert_eq(prv_decode_one(&chan, 1, 1000000000U), 333333);
  pbl_test_assert_eq(prv_decode_one(&chan, 2, 1000000000U), 666667);
  pbl_test_assert_eq(prv_decode_one(&chan, -2, 1000000000U), -666667);
  pbl_test_assert_eq(prv_decode_one(&chan, 6000, 1000000000U), 2000000000);
  pbl_test_assert(!s_saturated);
  pbl_test_assert_eq(prv_decode_one(&chan, 9000, 1000000000U), INT32_MAX);
  pbl_test_assert(s_saturated);
  pbl_test_assert_eq(prv_decode_one(&chan, -9000, 1000000000U), INT32_MIN);
  pbl_test_assert_eq(prv_decode_one(&chan, 9000000, 1000000000U), INT32_MAX);
}

PBL_TEST(sensor, frames_past_the_batch_are_rejected) {
  uint8_t data[2U * FRAME_SIZE] = {0};
  const struct pbl_sensor_batch batch = {
    .data = data,
    .chans = s_chans,
    .num_chans = PBL_ARRAY_SIZE(s_chans),
    .stride = FRAME_SIZE,
    .num_frames = 2U,
  };
  const struct pbl_sensor_chan_spec accel = PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL);
  int32_t out[6];

  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, accel, UM, 0U, 2U, out), 3);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, accel, UM, 1U, 2U, out), -EINVAL);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, accel, UM, 2U, 1U, out), -EINVAL);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, accel, UM, UINT16_MAX, 2U, out), -EINVAL);
  pbl_test_assert_eq(pbl_sensor_decode_raw(&batch, accel, 0U, 2U, out), 3);
  pbl_test_assert_eq(pbl_sensor_decode_raw(&batch, accel, 1U, 2U, out), -EINVAL);
}

PBL_TEST(sensor, reported_batches_are_decoded_and_freed) {
  prv_report_frames(3, false);

  pbl_test_assert_eq(s_batches, 1);
  pbl_test_assert_eq(s_decoded_n, 3);
  pbl_test_assert_eq(s_decoded[0], -10000);
  pbl_test_assert_eq(s_decoded[1], 1000);
  pbl_test_assert_eq(s_decoded[2], 100000);
  pbl_test_assert_eq(s_decoded[6], -30000);
  pbl_test_assert_eq(s_decoded[7], 3000);

  prv_report_frames(1, false);
  prv_report_frames(1, false);
  pbl_test_assert_eq(s_batches, 3);
}

PBL_TEST(sensor, held_buffers_wait_for_release) {
  s_hold = true;
  prv_report_frames(1, false);
  prv_report_frames(1, false);
  pbl_test_assert(pbl_sensor_buf_alloc(&s_fake, nullptr) == nullptr);

  pbl_sensor_release(&s_fake, &s_held[1]);
  s_hold = false;
  prv_report_frames(1, false);
  pbl_test_assert_eq(s_batches, 3);
  pbl_sensor_release(&s_fake, &s_held[0]);
}

PBL_TEST(sensor, driver_out_of_buffers_is_told_when_one_is_free) {
  s_hold = true;
  prv_report_frames(1, false);
  prv_report_frames(1, false);

  /* Nobody is waiting for a buffer yet. */
  pbl_sensor_release(&s_fake, &s_held[1]);
  pbl_test_assert(s_work == nullptr);
  prv_report_frames(1, false);

  pbl_test_assert(pbl_sensor_buf_alloc(&s_fake, nullptr) == nullptr);
  pbl_test_assert_eq(s_buf_ready_calls, 0);
  pbl_sensor_release(&s_fake, &s_held[0]);
  prv_run_work();
  pbl_test_assert_eq(s_buf_ready_calls, 1);

  /* Told once per time it ran out. */
  pbl_sensor_release(&s_fake, &s_held[2]);
  pbl_test_assert(s_work == nullptr);
  pbl_test_assert_eq(s_buf_ready_calls, 1);
}

PBL_TEST(sensor, batches_are_reported_in_order_from_work) {
  prv_report_frames(1, true);
  prv_report_frames(2, true);
  pbl_test_assert_eq(s_batches, 0);

  prv_run_work();
  pbl_test_assert_eq(s_batches, 2);
  pbl_test_assert_eq(s_decoded_n, 3);
  pbl_test_assert_eq(s_decoded[3], -20000);
  pbl_test_assert(pbl_sensor_buf_alloc(&s_fake, nullptr) != nullptr);
}

PBL_TEST(sensor, frame_times_count_back_from_the_last) {
  const struct pbl_sensor_batch batch = {.num_frames = 3, .timestamp_us = 1000, .interval_us = 100};

  pbl_test_assert_eq(pbl_sensor_num_frames(&batch, PBL_SENSOR_ACCEL), 3);
  pbl_test_assert_eq(pbl_sensor_frame_time(&batch, PBL_SENSOR_ACCEL, 0), 800);
  pbl_test_assert_eq(pbl_sensor_frame_time(&batch, PBL_SENSOR_ACCEL, 2), 1000);
}

PBL_TEST(sensor, event_attrs_apply_to_detected_events) {
  int32_t val = 2960;

  pbl_test_assert_eq(pbl_sensor_event_attr_set(&s_fake, PBL_SENSOR_EVENT_SHAKE,
                                               PBL_SENSOR_EVENT_ATTR_THRESHOLD, &val),
                     0);
  pbl_test_assert_eq(val, 3000);
  val = 0;
  pbl_test_assert_eq(pbl_sensor_event_attr_get(&s_fake, PBL_SENSOR_EVENT_SHAKE,
                                               PBL_SENSOR_EVENT_ATTR_THRESHOLD, &val),
                     0);
  pbl_test_assert_eq(val, 3000);
  pbl_test_assert_eq(pbl_sensor_event_attr_set(&s_fake, PBL_SENSOR_EVENT_DOUBLE_TAP,
                                               PBL_SENSOR_EVENT_ATTR_THRESHOLD, &val),
                     -ENOTSUP);
}

PBL_TEST(sensor, events_are_filtered_and_remapped) {
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = PBL_SENSOR_MOD_Y,
    .direction = 1,
  };

  pbl_sensor_report_event(&s_fake, &event);
  prv_run_work();
  pbl_test_assert_eq(s_events, 0);

  pbl_test_assert_eq(pbl_sensor_set_event(&s_fake, PBL_SENSOR_EVENT_SHAKE, true), 0);
  pbl_test_assert(pbl_sensor_get_event(&s_fake, PBL_SENSOR_EVENT_SHAKE));
  pbl_test_assert_eq(s_set_event_calls, 1);

  pbl_sensor_report_event(&s_fake, &event);
  prv_run_work();
  pbl_test_assert_eq(s_events, 1);
  pbl_test_assert_eq(s_event.mod, PBL_SENSOR_MOD_X);
  pbl_test_assert_eq(s_event.direction, -1);
}

static void prv_report_event(enum pbl_sensor_mod mod, int8_t direction) {
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = mod,
    .direction = direction,
  };

  pbl_sensor_report_event(&s_fake, &event);
  prv_run_work();
}

PBL_TEST(sensor, events_follow_the_mount_on_every_axis) {
  pbl_test_assert_eq(pbl_sensor_set_event(&s_fake, PBL_SENSOR_EVENT_SHAKE, true), 0);

  /* Sensor X is device Y. */
  prv_report_event(PBL_SENSOR_MOD_X, 1);
  pbl_test_assert_eq(s_event.mod, PBL_SENSOR_MOD_Y);
  pbl_test_assert_eq(s_event.direction, 1);

  /* Sensor Y is device -X. */
  prv_report_event(PBL_SENSOR_MOD_Y, -1);
  pbl_test_assert_eq(s_event.mod, PBL_SENSOR_MOD_X);
  pbl_test_assert_eq(s_event.direction, 1);

  prv_report_event(PBL_SENSOR_MOD_Z, -1);
  pbl_test_assert_eq(s_event.mod, PBL_SENSOR_MOD_Z);
  pbl_test_assert_eq(s_event.direction, -1);
  pbl_test_assert_eq(s_events, 3);

  /* Not an axis. */
  prv_report_event(PBL_SENSOR_MOD_NONE, 1);
  prv_report_event(PBL_SENSOR_MOD_TEMP_OBJECT, 1);
  pbl_test_assert_eq(s_events, 3);
}

PBL_TEST(sensor, listener_runs_without_the_device_lock) {
  pbl_sensor_lock(&s_fake);
  prv_report_frames(1, true);
  pbl_test_assert_eq(s_batches, 0);
  pbl_sensor_unlock(&s_fake);

  prv_run_work();
  pbl_test_assert_eq(s_batches, 1);
  pbl_test_assert(!s_locked_in_listener);
}

PBL_TEST(sensor, a_sensor_has_one_listener) {
  static const struct pbl_sensor_listener other = {.batch = prv_batch};

  pbl_test_assert_eq(pbl_sensor_set_listener(&s_fake, &other), -EBUSY);
  pbl_test_assert_eq(pbl_sensor_set_listener(&s_fake, &s_listener), 0);
  pbl_test_assert_eq(pbl_sensor_set_listener(&s_fake, nullptr), 0);
  pbl_test_assert_eq(pbl_sensor_set_listener(&s_fake, &other), 0);
  pbl_test_assert_eq(pbl_sensor_set_listener(&s_fake, nullptr), 0);
}

PBL_TEST(sensor, batches_without_a_listener_are_dropped) {
  prv_report_frames(1, true);
  prv_report_frames(1, true);
  pbl_test_assert_eq(pbl_sensor_set_listener(&s_fake, nullptr), 0);

  prv_run_work();
  pbl_test_assert_eq(s_batches, 0);
  pbl_test_assert(pbl_sensor_buf_alloc(&s_fake, nullptr) != nullptr);
  pbl_test_assert(pbl_sensor_buf_alloc(&s_fake, nullptr) != nullptr);
}

PBL_TEST(sensor, events_carry_their_time_and_wait_for_work) {
  struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = PBL_SENSOR_MOD_Z,
    .direction = 1,
    .timestamp_us = 4242U,
  };

  pbl_test_assert_eq(pbl_sensor_set_event(&s_fake, PBL_SENSOR_EVENT_SHAKE, true), 0);
  pbl_sensor_report_event(&s_fake, &event);
  pbl_test_assert_eq(s_events, 0);
  prv_run_work();
  pbl_test_assert_eq(s_events, 1);
  pbl_test_assert_eq(s_event.timestamp_us, 4242);

  /* Only so many wait for the listener. */
  for (uint32_t i = 0U; i < PBL_SENSOR_EVENT_QUEUE_SIZE + 2U; i++) {
    event.timestamp_us = i;
    pbl_sensor_report_event(&s_fake, &event);
  }
  prv_run_work();
  pbl_test_assert_eq(s_events, 1 + PBL_SENSOR_EVENT_QUEUE_SIZE);
  pbl_test_assert_eq(s_event.timestamp_us, PBL_SENSOR_EVENT_QUEUE_SIZE - 1U);
}

PBL_TEST(sensor, flush_asks_the_driver) {
  pbl_test_assert_eq(pbl_sensor_flush(&s_fake), 0);
  pbl_test_assert_eq(s_flush_calls, 1);
}

PBL_TEST(sensor, attributes_tell_the_values_they_take) {
  struct pbl_sensor_attr_avail avail;

  pbl_test_assert_eq(pbl_sensor_attr_get_avail(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                               PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &avail),
                     0);
  pbl_test_assert_eq(avail.kind, PBL_SENSOR_AVAIL_LIST);
  pbl_test_assert_eq(avail.num, 2);
  pbl_test_assert_eq(avail.vals[1], 25000);
  pbl_test_assert_eq(pbl_sensor_attr_get_avail(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                               PBL_SENSOR_ATTR_RANGE, &avail),
                     -ENOTSUP);
  pbl_test_assert_eq(pbl_sensor_attr_get_avail(&s_fake, PBL_SENSOR_SPEC(PBL_SENSOR_MAGN),
                                               PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &avail),
                     -ENOTSUP);
}

PBL_TEST(sensor, channels_are_listed) {
  const struct pbl_sensor_chan *chans;
  uint8_t num;

  chans = pbl_sensor_get_chans(&s_fake, &num);
  pbl_test_assert_eq(num, 4);
  pbl_test_assert_eq(chans[3].type, PBL_SENSOR_TEMP);
  pbl_test_assert(pbl_sensor_has_type(&s_fake, PBL_SENSOR_ACCEL));
  pbl_test_assert(pbl_sensor_has_type(&s_fake, PBL_SENSOR_TEMP));
  pbl_test_assert(!pbl_sensor_has_type(&s_fake, PBL_SENSOR_MAGN));
}

PBL_TEST(sensor, report_latency_becomes_frames) {
  pbl_test_assert_eq(pbl_sensor_latency_to_frames(PBL_SENSOR_LATENCY_NONE, 40000U, 32U), 0);
  pbl_test_assert_eq(pbl_sensor_latency_to_frames(0, 40000U, 32U), 1);
  pbl_test_assert_eq(pbl_sensor_latency_to_frames(39999, 40000U, 32U), 1);
  pbl_test_assert_eq(pbl_sensor_latency_to_frames(1000000, 40000U, 32U), 25);
  pbl_test_assert_eq(pbl_sensor_latency_to_frames(1000000, 10000U, 32U), 32);
  pbl_test_assert_eq(pbl_sensor_latency_to_frames(1000000, 0U, 32U), 1);
}

PBL_TEST(sensor, sampling_interval_is_measured) {
  struct pbl_sensor_rate rate;
  uint32_t measured;

  pbl_sensor_rate_reset(&rate, 40000U);
  pbl_test_assert_eq(pbl_sensor_rate_update(&rate, 1000000U, 25U), 40000);

  /* A part 2% slow: the measurement closes in on 40800. */
  for (uint64_t t = 1000000U + 25U * 40800U; t < 30000000U; t += 25U * 40800U) {
    (void)pbl_sensor_rate_update(&rate, t, 25U);
  }
  pbl_test_assert(rate.interval_us >= 40799U && rate.interval_us <= 40800U);

  /* A gap twice as long is frames lost, not the rate. */
  measured = rate.interval_us;
  pbl_test_assert_eq(pbl_sensor_rate_update(&rate, 40000000U, 25U), measured);

  pbl_sensor_rate_reset(&rate, 10000U);
  pbl_test_assert_eq(pbl_sensor_rate_update(&rate, 50000000U, 10U), 10000);
}

/*
 * A FIFO of tagged words: 'A', then X, Y and Z as S8 in m/s2, or 'T', then a temperature as S8 in
 * degrees.
 */
static const struct pbl_sensor_chan s_tagged_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 1, PBL_SENSOR_FMT_S8, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S8, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 3, PBL_SENSOR_FMT_S8, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 1, PBL_SENSOR_FMT_S8, 1, 1, 0, 0),
};

/* A word is as old as its place in the FIFO, for the test to tell. */
static const uint8_t *prv_next_tagged(const struct pbl_sensor_batch *batch, uint8_t type,
                                      uint16_t *pos, uint64_t *timestamp_us) {
  while (*pos < batch->size) {
    const uint8_t *word = &batch->data[*pos];
    const bool accel = word[0] == 'A';

    *timestamp_us = 1000U + *pos;
    *pos += accel ? 4U : 2U;
    if (type == (accel ? PBL_SENSOR_ACCEL : PBL_SENSOR_TEMP)) {
      return word;
    }
  }

  return nullptr;
}

PBL_TEST(sensor, frames_the_driver_finds_decode_like_any_other) {
  static const uint8_t data[] = {'A', 1, 2, 3, 'T', 20, 'A', 4, 5, 6, 'A', 7, 8, 9, 'T', 21};
  const struct pbl_sensor_batch batch = {
    .data = data,
    .chans = s_tagged_chans,
    .num_chans = PBL_ARRAY_SIZE(s_tagged_chans),
    .size = sizeof(data),
    .next_frame = prv_next_tagged,
  };
  const struct pbl_sensor_chan_spec accel = PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL);
  const struct pbl_sensor_chan_spec temp = PBL_SENSOR_SPEC(PBL_SENSOR_TEMP);
  int32_t out[6];

  pbl_test_assert_eq(pbl_sensor_num_frames(&batch, PBL_SENSOR_ACCEL), 3);
  pbl_test_assert_eq(pbl_sensor_num_frames(&batch, PBL_SENSOR_TEMP), 2);
  pbl_test_assert_eq(pbl_sensor_num_frames(&batch, PBL_SENSOR_MAGN), 0);

  /* Device X is sensor -Y, device Y is sensor X. */
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, accel, 1U, 1U, 2U, out), 3);
  pbl_test_assert_eq(out[0], -5);
  pbl_test_assert_eq(out[1], 4);
  pbl_test_assert_eq(out[2], 6);
  pbl_test_assert_eq(out[3], -8);
  pbl_test_assert_eq(out[4], 7);
  pbl_test_assert_eq(out[5], 9);

  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, temp, MILLI, 0U, 2U, out), 1);
  pbl_test_assert_eq(out[0], 20000);
  pbl_test_assert_eq(out[1], 21000);

  pbl_test_assert_eq(pbl_sensor_decode_raw(&batch, accel, 0U, 1U, out), 3);
  pbl_test_assert_eq(out[0], 1);
  pbl_test_assert_eq(out[2], 3);

  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, accel, 1U, 2U, 2U, out), -EINVAL);
  pbl_test_assert_eq(pbl_sensor_decode(&s_fake, &batch, temp, 1U, 2U, 1U, out), -EINVAL);
  pbl_test_assert_eq(pbl_sensor_decode_raw(&batch, temp, 0U, 3U, out), -EINVAL);

  pbl_test_assert_eq(pbl_sensor_frame_time(&batch, PBL_SENSOR_ACCEL, 0), 1000);
  pbl_test_assert_eq(pbl_sensor_frame_time(&batch, PBL_SENSOR_ACCEL, 2), 1010);
  pbl_test_assert_eq(pbl_sensor_frame_time(&batch, PBL_SENSOR_TEMP, 1), 1014);
}
