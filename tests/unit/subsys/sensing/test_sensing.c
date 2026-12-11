/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/sensing/sensing.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#include <fake_mutex.h>
#include <fake_pbl_malloc.h>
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

// Fake IMU: accel and gyro as S16 LE, in m/s2 and rad/s, read at a scale of 1000

#define FRAME_SIZE 6U
#define BATCH_MAX  32
#define SCALE      1000U

static const struct pbl_sensor_chan s_xl_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
};

static const struct pbl_sensor_chan s_gyro_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
};

// Both, at offsets past a FIFO word tag, for tagged batches
static const struct pbl_sensor_chan s_imu_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ANGL_VEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 1, 1, 0, 0),
};

static int32_t s_interval_us[PBL_SENSOR_TYPE_COUNT];
static int32_t s_forced_interval_us;
static int32_t s_latency_us[PBL_SENSOR_TYPE_COUNT];
// As a FIFO shared by all types keeps it: the last latency set, for any type
static int32_t s_device_latency_us;
static bool s_event_on[PBL_SENSOR_EVENT_COUNT];
static int s_event_calls;

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  return -ENODATA;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (s_forced_interval_us != 0 && *val != 0) {
        *val = pbl_sensor_us_to_mhz((uint32_t)s_forced_interval_us);
      }
      s_interval_us[spec.type] = (int32_t)pbl_sensor_mhz_to_us(*val);
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      s_latency_us[spec.type] = *val;
      s_device_latency_us = *val;
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  if (attr != PBL_SENSOR_ATTR_BATCH_MAX) {
    return -ENOTSUP;
  }

  *val = BATCH_MAX;
  return 0;
}

static int prv_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  s_event_on[type] = on;
  s_event_calls++;
  return 0;
}

static const struct pbl_sensor_ops s_ops = {
  .read = prv_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .set_event = prv_set_event,
};

PBL_SENSOR_STREAM_STATE_DEFINE(s_imu, 2, BATCH_MAX *FRAME_SIZE);
static const struct pbl_sensor s_imu =
    PBL_SENSOR_INIT(s_imu, "imu", nullptr, &s_ops, s_imu_chans,
                    PBL_BIT(PBL_SENSOR_EVENT_SHAKE) | PBL_BIT(PBL_SENSOR_EVENT_DOUBLE_TAP),
                    PBL_SENSOR_MOUNT_IDENTITY);

// Frames carry a running counter on X, so readers can check what they got
static uint16_t s_counter[PBL_SENSOR_TYPE_COUNT];
static uint64_t s_now_us[PBL_SENSOR_TYPE_COUNT];

static void prv_feed_type(enum pbl_sensor_type type, uint16_t frames, uint32_t interval_us) {
  pbl_sensor_lock(&s_imu);

  uint8_t *data = pbl_sensor_buf_alloc(&s_imu, nullptr);
  pbl_test_assert(data != nullptr);

  for (uint16_t i = 0U; i < frames; i++) {
    pbl_put_le16(s_counter[type]++, &data[i * FRAME_SIZE]);
    pbl_put_le16(0U, &data[i * FRAME_SIZE + 2U]);
    pbl_put_le16(0U, &data[i * FRAME_SIZE + 4U]);
  }

  s_now_us[type] += (uint64_t)frames * interval_us;

  pbl_sensor_report(&s_imu, &(const struct pbl_sensor_batch){
                              .data = data,
                              .chans = (type == PBL_SENSOR_ANGL_VEL) ? s_gyro_chans : s_xl_chans,
                              .num_chans = 3U,
                              .stride = FRAME_SIZE,
                              .num_frames = frames,
                              .timestamp_us = s_now_us[type] - interval_us,
                              .interval_us = interval_us,
                            });

  pbl_sensor_unlock(&s_imu);
  prv_run_work();
}

static void prv_feed(uint16_t frames) {
  uint32_t interval_us = (uint32_t)s_interval_us[PBL_SENSOR_ACCEL];

  while (frames > 0U) {
    uint16_t n = PBL_MIN(frames, (uint16_t)BATCH_MAX);

    prv_feed_type(PBL_SENSOR_ACCEL, n, interval_us);
    frames -= n;
  }
}

static int s_notified;
static bool s_notify_result;

static bool prv_notify(struct pbl_sensing_client *client) {
  s_notified++;
  return s_notify_result;
}

static int s_events_a;
static int s_events_b;

static void prv_event_a(struct pbl_sensing_client *client, const struct pbl_sensor_event *event) {
  s_events_a++;
}

static void prv_event_b(struct pbl_sensing_client *client, const struct pbl_sensor_event *event) {
  s_events_b++;
}

static struct pbl_sensing_client s_a;
static struct pbl_sensing_client s_b;

static void prv_client(struct pbl_sensing_client *c, enum pbl_sensor_type type,
                       uint32_t frequency_mhz, uint16_t batch) {
  *c = (struct pbl_sensing_client){
    .sensor = &s_imu,
    .type = type,
    .scale = SCALE,
    .frequency_mhz = frequency_mhz,
    .batch = batch,
    .notify = prv_notify,
  };
  pbl_test_assert_eq(pbl_sensing_client_add(c), 0);
}

PBL_TEST_SETUP(sensing) {
  static bool s_init;

  if (!s_init) {
    pbl_test_assert_eq(pbl_device_init(&s_imu.dev), 0);
    s_init = true;
  }

  memset(s_interval_us, 0, sizeof(s_interval_us));
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_latency_us); i++) {
    s_latency_us[i] = PBL_SENSOR_LATENCY_NONE;
  }
  s_device_latency_us = PBL_SENSOR_LATENCY_NONE;
  memset(s_event_on, 0, sizeof(s_event_on));
  memset(s_now_us, 0, sizeof(s_now_us));
  s_forced_interval_us = 0;
  s_event_calls = 0;
  s_notified = 0;
  s_notify_result = true;
  s_events_a = 0;
  s_events_b = 0;
}

PBL_TEST_TEARDOWN(sensing) {
  pbl_sensing_client_remove(&s_a);
  pbl_sensing_client_remove(&s_b);
  pbl_sensing_suspend(&s_imu, false);
}

PBL_TEST(sensing, the_shortest_interval_wins) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 10000U, 1U);
  prv_client(&s_b, PBL_SENSOR_ACCEL, 25000U, 1U);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ACCEL], 40000);

  pbl_sensing_client_remove(&s_b);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ACCEL], 100000);

  pbl_sensing_client_remove(&s_a);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ACCEL], 0);
}

PBL_TEST(sensing, the_shortest_batch_duration_wins) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 10000U, 11U);
  prv_client(&s_b, PBL_SENSOR_ACCEL, 25000U, 22U);
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], 22 * 40000);

  pbl_sensing_client_set_batch(&s_a, 3U);
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], 7 * 40000);

  pbl_sensing_client_set_batch(&s_a, 0U);
  pbl_sensing_client_set_batch(&s_b, 100U);
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], 100 * 40000);
}

PBL_TEST(sensing, a_slower_client_gets_evenly_decimated_frames) {
  int32_t xyz[25][3];
  uint64_t t_us;

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 25U);
  prv_client(&s_b, PBL_SENSOR_ACCEL, 10000U, 10U);
  uint16_t first = s_counter[PBL_SENSOR_ACCEL];

  prv_feed(25);

  pbl_test_assert_eq(pbl_sensing_available(&s_a), 25);
  pbl_test_assert_eq(pbl_sensing_available(&s_b), 10);
  pbl_test_assert_eq(pbl_sensing_read(&s_b, &xyz[0][0], 25U, &t_us), 10);
  pbl_test_assert_eq(t_us, 0);
  // The first frame at or after every 100 ms
  const int expected[] = {0, 3, 5, 8, 10, 13, 15, 18, 20, 23};
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(expected); i++) {
    pbl_test_assert_eq(xyz[i][0], (first + expected[i]) * 1000);
  }
  pbl_test_assert_eq(pbl_sensing_available(&s_b), 0);
}

PBL_TEST(sensing, a_rate_that_does_not_divide_drops_one_frame_in_26) {
  s_forced_interval_us = 38461;
  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 25U);

  prv_feed(26);

  pbl_test_assert_eq(pbl_sensing_sampling_frequency(&s_a), 26000);
  pbl_test_assert_eq(pbl_sensing_available(&s_a), 25);
}

PBL_TEST(sensing, a_jitter_free_rate_takes_every_tenth_frame) {
  int32_t xyz[4][3];

  s_forced_interval_us = 8000;
  prv_client(&s_a, PBL_SENSOR_ACCEL, 12500U, 1U);
  uint16_t first = s_counter[PBL_SENSOR_ACCEL];

  prv_feed(40);

  pbl_test_assert_eq(pbl_sensing_read(&s_a, &xyz[0][0], 4U, nullptr), 4);
  for (int i = 0; i < 4; i++) {
    pbl_test_assert_eq(xyz[i][0], (first + 10 * i) * 1000);
  }
}

PBL_TEST(sensing, an_armed_client_is_notified_once) {
  int32_t xyz[5][3];

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 5U);
  pbl_sensing_arm(&s_a, 5U);

  prv_feed(4);
  pbl_test_assert_eq(s_notified, 0);
  prv_feed(1);
  pbl_test_assert_eq(s_notified, 1);
  prv_feed(5);
  pbl_test_assert_eq(s_notified, 1);

  pbl_test_assert_eq(pbl_sensing_read(&s_a, &xyz[0][0], 5U, nullptr), 5);
  pbl_sensing_arm(&s_a, 5U);
  pbl_test_assert_eq(s_notified, 1);
  prv_feed(1);
  pbl_test_assert_eq(s_notified, 2);
}

PBL_TEST(sensing, a_refused_notification_stays_armed) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 1U);
  pbl_sensing_arm(&s_a, 1U);
  s_notify_result = false;

  prv_feed(1);
  prv_feed(1);
  s_notify_result = true;
  prv_feed(1);
  prv_feed(1);

  pbl_test_assert_eq(s_notified, 3);
}

PBL_TEST(sensing, frames_keep_their_timestamps_across_batches) {
  int32_t xyz[10][3];
  uint64_t t_us;

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 10U);
  prv_feed(3);
  prv_feed(3);

  pbl_test_assert_eq(pbl_sensing_read(&s_a, &xyz[0][0], 2U, &t_us), 2);
  pbl_test_assert_eq(t_us, 0);
  pbl_test_assert_eq(pbl_sensing_read(&s_a, &xyz[0][0], 10U, &t_us), 4);
  pbl_test_assert_eq(t_us, 2 * 40000);
}

PBL_TEST(sensing, a_client_without_batch_discards_frames) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 0U);

  prv_feed(10);

  pbl_test_assert_eq(pbl_sensing_available(&s_a), 0);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ACCEL], 40000);
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], PBL_SENSOR_LATENCY_NONE);
}

PBL_TEST(sensing, a_lagging_client_loses_its_oldest_frames_alone) {
  int32_t xyz[3];
  uint16_t expected;

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 1U);
  prv_client(&s_b, PBL_SENSOR_ACCEL, 25000U, 1U);
  expected = s_counter[PBL_SENSOR_ACCEL];

  for (int i = 0; i < 1000; i++) {
    prv_feed_type(PBL_SENSOR_ACCEL, (uint16_t)(1 + i % 7), 40000U);
    while (pbl_sensing_read(&s_a, xyz, 1U, nullptr) == 1U) {
      pbl_test_assert_eq(xyz[0], (int16_t)expected * 1000);
      expected++;
    }
  }

  pbl_test_assert_eq(expected, s_counter[PBL_SENSOR_ACCEL]);
  pbl_test_assert_eq(pbl_sensing_lost(&s_a), 0);
  pbl_test_assert(pbl_sensing_lost(&s_b) > 0U);
  pbl_test_assert(pbl_sensing_available(&s_b) <= 2U * BATCH_MAX * 2U);

  // The lagging client reads in order from where it is left
  uint16_t prev = 0U;
  bool first = true;
  while (pbl_sensing_read(&s_b, xyz, 1U, nullptr) == 1U) {
    uint16_t v = (uint16_t)(xyz[0] / 1000);
    if (!first) {
      pbl_test_assert_eq(v, (uint16_t)(prev + 1U));
    }
    prev = v;
    first = false;
  }
  pbl_test_assert_eq((uint16_t)(prev + 1U), s_counter[PBL_SENSOR_ACCEL]);
}

PBL_TEST(sensing, a_client_reading_in_time_loses_nothing_across_wrapping) {
  int32_t xyz[16][3];
  uint16_t expected;

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 16U);
  expected = s_counter[PBL_SENSOR_ACCEL];

  // Contiguous single frames merge into records; the client reads a few at a time, well within
  // the buffer, while it wraps many times
  for (int i = 0; i < 3000; i++) {
    prv_feed_type(PBL_SENSOR_ACCEL, 1U, 40000U);
    if ((i % 16) == 15) {
      uint16_t got = pbl_sensing_read(&s_a, &xyz[0][0], 16U, nullptr);
      pbl_test_assert_eq(got, 16);
      for (uint16_t k = 0U; k < got; k++) {
        pbl_test_assert_eq(xyz[k][0], (int16_t)expected * 1000);
        expected++;
      }
    }
  }

  pbl_test_assert_eq(pbl_sensing_lost(&s_a), 0);
}

PBL_TEST(sensing, batches_that_are_not_contiguous_survive_wrapping) {
  int32_t xyz[BATCH_MAX][3];
  uint16_t expected;
  uint32_t seed = 1U;

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 1U);
  expected = s_counter[PBL_SENSOR_ACCEL];

  for (int i = 0; i < 2000; i++) {
    seed = seed * 1103515245U + 12345U;
    uint16_t n = (uint16_t)(1U + (seed >> 16) % BATCH_MAX);

    // A gap in time starts a new record every time
    s_now_us[PBL_SENSOR_ACCEL] += 1000000U;
    prv_feed_type(PBL_SENSOR_ACCEL, n, 40000U);
    expected += pbl_sensing_lost(&s_a);

    if ((seed >> 8) % 3U != 0U) {
      uint16_t got;
      while ((got = pbl_sensing_read(&s_a, &xyz[0][0], (uint16_t)((seed >> 4) % BATCH_MAX + 1U),
                                     nullptr)) > 0U) {
        for (uint16_t k = 0U; k < got; k++) {
          pbl_test_assert_eq(xyz[k][0], (int16_t)expected * 1000);
          expected++;
        }
      }
    }
  }

  pbl_test_assert(expected == s_counter[PBL_SENSOR_ACCEL] ||
                  pbl_sensing_available(&s_a) ==
                      (uint16_t)(s_counter[PBL_SENSOR_ACCEL] - expected));
}

PBL_TEST(sensing, events_are_enabled_while_wanted) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 0U, 0U);
  prv_client(&s_b, PBL_SENSOR_ACCEL, 0U, 0U);
  s_a.event = prv_event_a;
  s_b.event = prv_event_b;

  pbl_sensing_client_set_events(&s_a, PBL_BIT(PBL_SENSOR_EVENT_SHAKE));
  pbl_sensing_client_set_events(
      &s_b, PBL_BIT(PBL_SENSOR_EVENT_SHAKE) | PBL_BIT(PBL_SENSOR_EVENT_DOUBLE_TAP));
  pbl_test_assert(s_event_on[PBL_SENSOR_EVENT_SHAKE]);
  pbl_test_assert(s_event_on[PBL_SENSOR_EVENT_DOUBLE_TAP]);
  pbl_test_assert_eq(s_event_calls, 2);

  pbl_sensor_lock(&s_imu);
  pbl_sensor_report_event(&s_imu, &(const struct pbl_sensor_event){
                                    .type = PBL_SENSOR_EVENT_DOUBLE_TAP,
                                    .mod = PBL_SENSOR_MOD_X,
                                    .direction = 1,
                                  });
  pbl_sensor_report_event(&s_imu, &(const struct pbl_sensor_event){
                                    .type = PBL_SENSOR_EVENT_SHAKE,
                                    .mod = PBL_SENSOR_MOD_X,
                                    .direction = 1,
                                  });
  pbl_sensor_unlock(&s_imu);
  prv_run_work();
  pbl_test_assert_eq(s_events_a, 1);
  pbl_test_assert_eq(s_events_b, 2);

  pbl_sensing_client_remove(&s_b);
  pbl_test_assert(s_event_on[PBL_SENSOR_EVENT_SHAKE]);
  pbl_test_assert(!s_event_on[PBL_SENSOR_EVENT_DOUBLE_TAP]);

  pbl_sensing_client_remove(&s_a);
  pbl_test_assert(!s_event_on[PBL_SENSOR_EVENT_SHAKE]);
}

PBL_TEST(sensing, a_suspended_sensor_samples_nothing) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 5U);
  pbl_sensing_client_set_events(&s_a, PBL_BIT(PBL_SENSOR_EVENT_SHAKE));
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], 5 * 40000);

  pbl_sensing_suspend(&s_imu, true);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ACCEL], 0);
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], PBL_SENSOR_LATENCY_NONE);
  pbl_test_assert(!s_event_on[PBL_SENSOR_EVENT_SHAKE]);

  prv_feed_type(PBL_SENSOR_ACCEL, 5U, 40000U);
  pbl_test_assert_eq(pbl_sensing_available(&s_a), 0);

  pbl_sensing_suspend(&s_imu, false);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ACCEL], 40000);
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], 5 * 40000);
  pbl_test_assert(s_event_on[PBL_SENSOR_EVENT_SHAKE]);
}

PBL_TEST(sensing, unread_frames_are_lost_across_a_suspend) {
  int32_t xyz[5][3];

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 5U);
  prv_feed(5);
  pbl_test_assert_eq(pbl_sensing_read(&s_a, &xyz[0][0], 3U, nullptr), 3);

  pbl_sensing_suspend(&s_imu, true);
  pbl_sensing_suspend(&s_imu, false);
  pbl_sensing_arm(&s_a, 5U);
  uint16_t first = s_counter[PBL_SENSOR_ACCEL];
  prv_feed(5);

  pbl_test_assert_eq(s_notified, 1);
  pbl_test_assert_eq(pbl_sensing_lost(&s_a), 2);
  pbl_test_assert_eq(pbl_sensing_read(&s_a, &xyz[0][0], 5U, nullptr), 5);
  pbl_test_assert_eq(xyz[0][0], (int16_t)first * 1000);
}

PBL_TEST(sensing, the_latest_frame_needs_no_sensor_access) {
  int32_t xyz[3];
  uint64_t t_us;

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 1U);
  prv_feed(3);

  pbl_test_assert_eq(pbl_sensing_latest(&s_imu, PBL_SENSOR_ACCEL, SCALE, xyz, &t_us), 0);
  pbl_test_assert_eq(xyz[0], (int16_t)(s_counter[PBL_SENSOR_ACCEL] - 1U) * 1000);
  pbl_test_assert_eq(t_us, 2 * 40000);

  pbl_sensing_client_remove(&s_a);
  pbl_test_assert_eq(pbl_sensing_latest(&s_imu, PBL_SENSOR_ACCEL, SCALE, xyz, &t_us), -ENODATA);
}

PBL_TEST(sensing, types_are_buffered_apart) {
  int32_t xyz[3];

  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 25U);
  prv_client(&s_b, PBL_SENSOR_ANGL_VEL, 100000U, 100U);

  // Every type gets the shortest latency, which may apply to the whole device
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ACCEL], 25 * 40000);
  pbl_test_assert_eq(s_latency_us[PBL_SENSOR_ANGL_VEL], 25 * 40000);

  prv_feed_type(PBL_SENSOR_ANGL_VEL, 8U, 10000U);
  prv_feed_type(PBL_SENSOR_ACCEL, 2U, 40000U);

  pbl_test_assert_eq(pbl_sensing_available(&s_a), 2);
  pbl_test_assert_eq(pbl_sensing_available(&s_b), 8);
  pbl_test_assert_eq(pbl_sensing_read(&s_b, xyz, 1U, nullptr), 1);
  pbl_test_assert_eq(xyz[0], (int16_t)(s_counter[PBL_SENSOR_ANGL_VEL] - 8U) * 1000);
}

// Tagged FIFO words: a tag, the type, then a frame. Every fifth word is accel, the rest gyro.
#define WORD_SIZE (1U + FRAME_SIZE)
#define WORDS     20U

static uint64_t s_tagged_t0_us;

static const uint8_t *prv_next_frame(const struct pbl_sensor_batch *batch, uint8_t type,
                                     uint16_t *pos, uint64_t *timestamp_us) {
  while (*pos + WORD_SIZE <= batch->size) {
    const uint8_t *word = batch->data + *pos;
    uint16_t w = *pos / WORD_SIZE;

    *pos += WORD_SIZE;
    if (word[0] == type) {
      *timestamp_us = s_tagged_t0_us + (uint64_t)w * 10000U;
      return word + 1U;
    }
  }

  return nullptr;
}

PBL_TEST(sensing, a_type_stopping_leaves_the_latency_to_the_others) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 25U);
  prv_client(&s_b, PBL_SENSOR_ANGL_VEL, 100000U, 100U);
  pbl_test_assert_eq(s_device_latency_us, 25 * 40000);

  pbl_sensing_client_remove(&s_b);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ANGL_VEL], 0);
  pbl_test_assert_eq(s_device_latency_us, 25 * 40000);

  prv_client(&s_b, PBL_SENSOR_ANGL_VEL, 100000U, 100U);
  pbl_sensing_client_remove(&s_a);
  pbl_test_assert_eq(s_interval_us[PBL_SENSOR_ACCEL], 0);
  pbl_test_assert_eq(s_device_latency_us, 100 * 10000);

  pbl_sensing_client_remove(&s_b);
  pbl_test_assert_eq(s_device_latency_us, PBL_SENSOR_LATENCY_NONE);
}

PBL_TEST(sensing, tagged_batches_are_split_by_type) {
  int32_t xyz[16][3];
  uint64_t t_us;

  prv_client(&s_a, PBL_SENSOR_ACCEL, 20000U, 4U);
  prv_client(&s_b, PBL_SENSOR_ANGL_VEL, 100000U, 16U);
  uint16_t xl_first = s_counter[PBL_SENSOR_ACCEL];
  uint16_t gy_first = s_counter[PBL_SENSOR_ANGL_VEL];
  s_tagged_t0_us = 1000000U;

  pbl_sensor_lock(&s_imu);
  uint8_t *data = pbl_sensor_buf_alloc(&s_imu, nullptr);
  pbl_test_assert(data != nullptr);
  for (uint16_t w = 0U; w < WORDS; w++) {
    uint8_t type = (w % 5U == 4U) ? PBL_SENSOR_ACCEL : PBL_SENSOR_ANGL_VEL;
    uint8_t *word = &data[w * WORD_SIZE];

    word[0] = type;
    pbl_put_le16(s_counter[type]++, &word[1]);
    pbl_put_le16(0U, &word[3]);
    pbl_put_le16(0U, &word[5]);
  }
  pbl_sensor_report(&s_imu, &(const struct pbl_sensor_batch){
                              .data = data,
                              .chans = s_imu_chans,
                              .num_chans = PBL_ARRAY_SIZE(s_imu_chans),
                              .size = WORDS * WORD_SIZE,
                              .timestamp_us = s_tagged_t0_us + (WORDS - 1U) * 10000U,
                              .next_frame = prv_next_frame,
                            });
  pbl_sensor_unlock(&s_imu);
  prv_run_work();

  pbl_test_assert_eq(pbl_sensing_available(&s_a), 4);
  pbl_test_assert_eq(pbl_sensing_read(&s_a, &xyz[0][0], 4U, &t_us), 4);
  pbl_test_assert_eq(t_us, s_tagged_t0_us + 4U * 10000U);
  for (int i = 0; i < 4; i++) {
    pbl_test_assert_eq(xyz[i][0], (int16_t)(xl_first + i) * 1000);
  }

  pbl_test_assert_eq(pbl_sensing_read(&s_b, &xyz[0][0], 16U, &t_us), 16);
  pbl_test_assert_eq(t_us, s_tagged_t0_us);
  for (int i = 0; i < 16; i++) {
    pbl_test_assert_eq(xyz[i][0], (int16_t)(gy_first + i) * 1000);
  }
}

PBL_TEST(sensing, an_invalid_scale_is_refused) {
  struct pbl_sensing_client c = {
    .sensor = &s_imu,
    .type = PBL_SENSOR_ACCEL,
    .scale = 1024U,
    .frequency_mhz = 10000U,
  };

  pbl_test_assert_eq(pbl_sensing_client_add(&c), -EINVAL);
}

PBL_TEST(sensing, a_client_holding_the_lock_is_still_notified) {
  prv_client(&s_a, PBL_SENSOR_ACCEL, 25000U, 1U);
  pbl_sensing_arm(&s_a, 1U);

  pbl_sensing_lock(&s_imu);
  prv_feed(1);
  pbl_sensing_unlock(&s_imu);

  pbl_test_assert_eq(s_notified, 1);
  pbl_test_assert_eq(pbl_sensing_available(&s_a), 1);
}

PBL_TEST(sensing, a_client_of_a_missing_type_is_refused) {
  struct pbl_sensing_client c = {
    .sensor = &s_imu,
    .type = PBL_SENSOR_MAGN,
    .scale = SCALE,
    .frequency_mhz = 10000U,
  };

  pbl_test_assert_eq(pbl_sensing_client_add(&c), -ENOTSUP);
}
