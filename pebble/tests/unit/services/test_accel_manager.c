/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/compiler.h>
#include <pbl/sensing/sensing.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/wire/wire.h>

#include <fake_app_manager.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_sys_work.h>
#include <pbl_test.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>
#include <pebble/services/accel_manager.h>

//! Fake domains, one per task
static struct pbl_wire_domain s_task_domains[NumPebbleTask];

struct pbl_wire_domain *pebble_task_wire_domain(PebbleTask task) {
  return &s_task_domains[task];
}

PebbleTask pebble_task_for_wire_domain(const struct pbl_wire_domain *domain) {
  return (PebbleTask)(domain - s_task_domains);
}

// helpers from accel manager
extern struct pbl_sensing_client *test_accel_manager_get_client(AccelManagerState *state);
extern void test_accel_manager_reset(void);

// Last shake published to the shake subscribers
static int s_shake_count;
static void *s_last_shake;
static int s_motion_backlight_count;

void pbl_wire_publish(struct pbl_wire_channel *subscribers, void *data) {
  if (subscribers == &accel_shake_chan) {
    s_shake_count++;
    s_last_shake = data;
  } else if (subscribers == &accel_motion_backlight_chan) {
    s_motion_backlight_count++;
  }
}

// stub
void sys_vibe_history_start_collecting(void) {
}
void sys_vibe_history_stop_collecting(void) {
}
int32_t sys_vibe_get_vibe_strength(void) {
  return 0;
}
int32_t vibes_get_vibe_strength(void) {
  return 0;
}
uint32_t vibes_get_time_since_last_vibe_ms(void) {
  return UINT32_MAX;
}
bool shell_prefs_get_accel_shake_log_info_enabled(void) {
  return false;
}
struct pbl_msgq *pebble_task_get_to_queue(PebbleTask task) {
  return nullptr;
}

// Fake accelerometer, through the real class layer
static int s_sampling_interval_us = 1000000 / ACCEL_SAMPLING_25HZ;
static int32_t s_latency_us = PBL_SENSOR_LATENCY_NONE;
static int s_num_samples = 0;

#define FAKE_BATCH_MAX 32

static void prv_update_num_samples(void) {
  s_num_samples =
      pbl_sensor_latency_to_frames(s_latency_us, (uint32_t)s_sampling_interval_us, FAKE_BATCH_MAX);
}

//! If true, ignore attempts to change the sampling interval
static bool s_force_sampling_interval;

static const struct pbl_sensor_chan s_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 196133, 20, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 196133, 20, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 196133, 20, -6, 0),
};

//! The same frames in mm/s2, which do not fall on whole mg
static const struct pbl_sensor_chan s_chans_mms2[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 1000, 1, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 1000, 1, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 1000, 1, -6, 0),
};

//! What a read returns, in mg unless the test picks other channels
static int16_t s_read_mg[3];
static const struct pbl_sensor_chan *s_read_chans;

//! Wall clock and uptime
static uint64_t s_realtime_ms;
static uint64_t s_uptime_ms;

uint64_t pbl_realtime_ms(void) {
  return s_realtime_ms;
}

uint64_t pbl_uptime_ms(void) {
  return s_uptime_ms;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  for (int i = 0; i < 3; i++) {
    pbl_put_le16((uint16_t)s_read_mg[i], &frame->data[i * 2]);
  }
  frame->chans = s_read_chans;
  frame->num_chans = PBL_ARRAY_SIZE(s_chans);
  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (!s_force_sampling_interval) {
        s_sampling_interval_us = (int)pbl_sensor_mhz_to_us(*val);
      }
      *val = pbl_sensor_us_to_mhz((uint32_t)s_sampling_interval_us);
      prv_update_num_samples();
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      s_latency_us = *val;
      prv_update_num_samples();
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = pbl_sensor_us_to_mhz((uint32_t)s_sampling_interval_us);
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = s_latency_us;
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = FAKE_BATCH_MAX;
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  return 0;
}

//! Shake threshold the service last set, in mm/s2
static int32_t s_shake_threshold;

static int prv_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  s_shake_threshold = *val;
  return 0;
}

static int prv_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  *val = s_shake_threshold;
  return 0;
}

static const struct pbl_sensor_ops s_fake_ops = {
  .read = prv_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .set_event = prv_set_event,
  .event_attr_set = prv_event_attr_set,
  .event_attr_get = prv_event_attr_get,
};

PBL_SENSOR_STREAM_STATE_DEFINE(s_fake_accel, 2, 6);
static const struct pbl_sensor s_fake_accel =
    PBL_SENSOR_INIT(s_fake_accel, "accel", nullptr, &s_fake_ops, s_chans,
                    PBL_BIT(PBL_SENSOR_EVENT_SHAKE) | PBL_BIT(PBL_SENSOR_EVENT_DOUBLE_TAP),
                    PBL_SENSOR_MOUNT_IDENTITY);
const struct pbl_sensor *const ACCEL = &s_fake_accel;

// The class work runs as soon as it is submitted
bool pbl_work_submit(struct pbl_workq *q, struct pbl_work *work) {
  work->fn(work);
  return true;
}

// Nothing may be locked with the device lock held
static int s_device_lock_depth;

int pbl_mutex_lock_lr(struct pbl_mutex *m, pbl_timeout_t timeout, uintptr_t lr) {
  if (m == &s_fake_accel_sensor_state.lock) {
    s_device_lock_depth++;
  } else {
    pbl_test_assert_eq(s_device_lock_depth, 0);
  }
  return 0;
}

void pbl_mutex_unlock(struct pbl_mutex *m) {
  if (m == &s_fake_accel_sensor_state.lock) {
    s_device_lock_depth--;
  }
}

// Data events for a SysWorkqHigh subscriber land here, so a test can count them
static int s_posted_events;
static bool s_new_timer_queue_full;

void pbl_sys_work_call_high_from_isr(pbl_work_call_fn_t cb, void *data) {
}
bool pbl_sys_work_call_high(pbl_work_call_fn_t cb, void *data) {
  if (s_new_timer_queue_full) {
    return false;
  }
  s_posted_events++;
  return true;
}

// Unit Test Code

PBL_TEST_SETUP(accel_manager) {
  pbl_test_assert_eq(pbl_device_init(&s_fake_accel.dev), 0);
  accel_manager_init();

  s_sampling_interval_us = 1000000 / ACCEL_SAMPLING_25HZ;
  s_latency_us = PBL_SENSOR_LATENCY_NONE;
  s_num_samples = 0;
  s_device_lock_depth = 0;
  s_force_sampling_interval = false;
  s_posted_events = 0;
  s_new_timer_queue_full = false;
  s_read_chans = s_chans;
  s_realtime_ms = 0;
  s_uptime_ms = 0;
}

PBL_TEST_TEARDOWN(accel_manager) {
  accel_manager_set_rotated(false);
  (void)pbl_sensor_set_event(ACCEL, PBL_SENSOR_EVENT_SHAKE, false);
  test_accel_manager_reset();
  fake_sys_work_callbacks_cleanup();
}

static void prv_noop_sample_handler(void *context) {
}

static uint64_t s_now_us;

// Feeds a sample in from the driver, in mg, at a rate
static void prv_feed_xyz_at(int rate_hz, int16_t x, int16_t y, int16_t z) {
  uint8_t *frame = pbl_sensor_buf_alloc(ACCEL, nullptr);
  pbl_test_assert(frame != nullptr);
  pbl_put_le16((uint16_t)x, &frame[0]);
  pbl_put_le16((uint16_t)y, &frame[2]);
  pbl_put_le16((uint16_t)z, &frame[4]);
  const struct pbl_sensor_batch batch = {
    .data = frame,
    .chans = s_chans,
    .num_chans = PBL_ARRAY_SIZE(s_chans),
    .stride = 6,
    .num_frames = 1,
    .timestamp_us = s_now_us,
    .interval_us = 1000000 / rate_hz,
  };

  pbl_sensor_report(ACCEL, &batch);
  s_now_us += 1000000 / rate_hz;
}

static void prv_feed_xyz(int16_t x, int16_t y, int16_t z) {
  prv_feed_xyz_at(ACCEL_SAMPLING_25HZ, x, y, z);
}

// Feeds samples in from the driver at a rate, one batch per sample
static void prv_feed_at(int rate_hz, int count) {
  for (int i = 0; i < count; i++) {
    prv_feed_xyz_at(rate_hz, (int16_t)i, 0, 0);
  }
}

// Feeds samples in from the driver, one sampling interval apart
static void prv_feed(int count) {
  prv_feed_at(ACCEL_SAMPLING_25HZ, count);
}

static void prv_validate_sample_rates(int *arr, int num_samples) {
  for (int i = 0; i < num_samples; i++) {
    // force a compiler error if user has not added all possible sample rates to array
    switch ((AccelSamplingRate)arr[i]) {
      case ACCEL_SAMPLING_10HZ:
      case ACCEL_SAMPLING_25HZ:
      case ACCEL_SAMPLING_50HZ:
      case ACCEL_SAMPLING_100HZ:
        break;
      default:
        pbl_test_assert(0);
    }
  }
}

static void prv_run_accel_test(int *sample_arr, int num_items) {
  PebbleTask tasks[] = {PebbleTask_Main, PebbleTask_Worker, PebbleTask_App};
  AccelManagerState *sessions[3];

  if (num_items > 3) {
    return; // we only support 3 simultaneous subscribers
  }

  int fastest_rate = 0;
  AccelRawData fake_buf[1];
  for (int i = 0; i < num_items; i++) {
    if (fastest_rate < sample_arr[i]) {
      fastest_rate = sample_arr[i];
    }

    sessions[i] =
        sys_accel_manager_data_subscribe(sample_arr[i], prv_noop_sample_handler, nullptr, tasks[i]);

    // buffer size of 1
    sys_accel_manager_set_sample_buffer(sessions[i], fake_buf, 1);
  }

  pbl_test_assert_eq(1000000 / s_sampling_interval_us, fastest_rate);
  pbl_test_assert_eq(s_num_samples, 1);

  // Each subscriber gets its own rate out of a second of samples, kept waiting
  for (int i = 0; i < num_items; i++) {
    pbl_sensing_arm(test_accel_manager_get_client(sessions[i]), 0U);
  }
  prv_feed_at(fastest_rate, fastest_rate);
  for (int i = 0; i < num_items; i++) {
    struct pbl_sensing_client *client = test_accel_manager_get_client(sessions[i]);
    pbl_test_assert_eq(pbl_sensing_available(client), sample_arr[i]);
    pbl_sensing_discard(client);
  }

  for (int i = 0; i < num_items; i++) {
    sys_accel_manager_data_unsubscribe(sessions[i]);
    stub_pebble_tasks_set_current(tasks[i]);
  }
}

// enumerate through all possible sampling rate combinations and confirm
// that the correct frequency is selected
#define SHAKE_MIN CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MIN
#define SHAKE_MAX CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MAX
#define SHAKE_MID (SHAKE_MAX - (SHAKE_MAX - SHAKE_MIN) / 2)

PBL_TEST(accel_manager, sensitivity_sets_the_shake_threshold) {
  accel_manager_update_sensitivity(100);
  pbl_test_assert_eq(s_shake_threshold, SHAKE_MIN);
  accel_manager_update_sensitivity(0);
  pbl_test_assert_eq(s_shake_threshold, SHAKE_MAX);
  accel_manager_update_sensitivity(50);
  pbl_test_assert_eq(s_shake_threshold, SHAKE_MID);
  accel_enable_high_sensitivity(true);
  pbl_test_assert_eq(s_shake_threshold, SHAKE_MIN);
  accel_enable_high_sensitivity(false);
  pbl_test_assert_eq(s_shake_threshold, SHAKE_MID);
}

PBL_TEST(accel_manager, high_sensitivity_gives_back_the_drivers_threshold) {
  s_shake_threshold = 4321;

  accel_enable_high_sensitivity(true);
  pbl_test_assert_eq(s_shake_threshold, SHAKE_MIN);
  accel_enable_high_sensitivity(true);
  pbl_test_assert_eq(s_shake_threshold, SHAKE_MIN);
  accel_enable_high_sensitivity(false);
  pbl_test_assert_eq(s_shake_threshold, 4321);
}

#ifdef TEST_WK_THS_CODE_MAX
//! Code the LIS2DW12 and LSM6DSO program at ±4 g, the lowest not below @p mm_s2
static int64_t prv_wk_ths_code_4g(int32_t mm_s2) {
  const int64_t num = 4000LL * 196133;
  const int64_t den = 64 * 20000;

  return mm_s2 <= 0 ? 0 : (((int64_t)mm_s2 * 2 - 1) * den + 2 * num - 1) / (2 * num);
}

PBL_TEST(accel_manager, sensitivity_keeps_the_original_wake_up_codes) {
  for (int32_t percent = 0; percent <= 100; percent++) {
    accel_manager_update_sensitivity(percent);
    pbl_test_assert_eq(prv_wk_ths_code_4g(s_shake_threshold),
                       TEST_WK_THS_CODE_MAX - percent * (TEST_WK_THS_CODE_MAX - 1) / 100);
  }
}
#endif

PBL_TEST(accel_manager, samples_round_to_the_nearest_mg) {
  AccelData data;

  /* 1 mg is 9.80665 mm/s2. */
  s_read_chans = s_chans_mms2;
  s_read_mg[0] = 5;
  s_read_mg[1] = -5;
  s_read_mg[2] = -4;
  pbl_test_assert_eq(sys_accel_manager_peek(&data), 0);
  pbl_test_assert_eq(data.x, 1);
  pbl_test_assert_eq(data.y, -1);
  pbl_test_assert_eq(data.z, 0);

  s_read_mg[0] = -9807;
  s_read_mg[1] = -14;
  s_read_mg[2] = -15;
  pbl_test_assert_eq(sys_accel_manager_peek(&data), 0);
  pbl_test_assert_eq(data.x, -1000);
  pbl_test_assert_eq(data.y, -1);
  pbl_test_assert_eq(data.z, -2);
}

PBL_TEST(accel_manager, rotation_inverts_x_and_y) {
  AccelData data;

  s_read_mg[0] = 1;
  s_read_mg[1] = 2;
  s_read_mg[2] = 3;
  pbl_test_assert_eq(sys_accel_manager_peek(&data), 0);
  pbl_test_assert_eq(data.x, 1);
  pbl_test_assert_eq(data.y, 2);
  pbl_test_assert_eq(data.z, 3);

  accel_manager_set_rotated(true);
  pbl_test_assert_eq(sys_accel_manager_peek(&data), 0);
  pbl_test_assert_eq(data.x, -1);
  pbl_test_assert_eq(data.y, -2);
  pbl_test_assert_eq(data.z, 3);
  accel_manager_set_rotated(false);
}

PBL_TEST(accel_manager, subscription_sampling_rates) {
  int sample_rates[] = {
    ACCEL_SAMPLING_10HZ, ACCEL_SAMPLING_25HZ, ACCEL_SAMPLING_50HZ, ACCEL_SAMPLING_100HZ
  };
  prv_validate_sample_rates(sample_rates, PBL_ARRAY_SIZE(sample_rates));

  int poss_rates = PBL_ARRAY_SIZE(sample_rates);
  int max_permutations = 0x1 << poss_rates;

  for (int mask = 0; mask < max_permutations; mask++) {
    int count = PBL_POPCOUNT(mask);
    if (count == 0) {
      continue; // we don't care about the empty set
    }

    int test_rates[count];
    int idx = 0;
    for (int j = 0; j < poss_rates; j++) {
      if ((mask & (0x1 << j)) != 0) {
        test_rates[idx] = sample_rates[j];
        idx++;
      }
    }

    printf("Testing: ");
    for (int i = 0; i < count; i++) {
      printf("%d ", sample_rates[i]);
    }
    printf("\n");

    prv_run_accel_test(test_rates, count);
  }
}

PBL_TEST(accel_manager, jitterfree) {
  // Force the fake accel to only support the 125hz sample rate.
  s_force_sampling_interval = true;
  s_sampling_interval_us = (1000000000 / 125000);

  AccelRawData fake_buf[1];

  AccelManagerState *state = sys_accel_manager_data_subscribe(
      ACCEL_SAMPLING_25HZ, prv_noop_sample_handler, nullptr, PebbleTask_Main);
  uint32_t resulting_mhz = accel_manager_set_jitterfree_sampling_rate(state, 12500);
  sys_accel_manager_set_sample_buffer(state, fake_buf, PBL_ARRAY_SIZE(fake_buf));

  pbl_test_assert_eq(resulting_mhz, 12500);

  // Every tenth sample of the 125 Hz the accelerometer runs at, kept waiting
  pbl_sensing_arm(test_accel_manager_get_client(state), 0U);
  prv_feed_at(125, 20);
  pbl_test_assert_eq(pbl_sensing_available(test_accel_manager_get_client(state)), 2);
}

PBL_TEST(accel_manager, batched_samples) {
  AccelRawData fake_buf[30];

  stub_pebble_tasks_set_current(PebbleTask_Main);
  AccelManagerState *main_session = sys_accel_manager_data_subscribe(
      ACCEL_SAMPLING_10HZ, prv_noop_sample_handler, nullptr, PebbleTask_Main);
  sys_accel_manager_set_sample_buffer(main_session, fake_buf, 11);

  stub_pebble_tasks_set_current(PebbleTask_Worker);
  AccelManagerState *worker_session = sys_accel_manager_data_subscribe(
      ACCEL_SAMPLING_25HZ, prv_noop_sample_handler, nullptr, PebbleTask_Main);
  sys_accel_manager_set_sample_buffer(worker_session, fake_buf, 22);

  pbl_test_assert_eq(s_num_samples, 22);

  stub_pebble_tasks_set_current(PebbleTask_Main);
  sys_accel_manager_set_sample_buffer(main_session, fake_buf, 3);
  pbl_test_assert_eq(s_num_samples, 7); /* 300ms / (1000ms / 25 samps) */
}

// Data events
//////////////////////////////////////////

static AccelManagerState *prv_subscribe_on(PebbleTask task) {
  s_now_us = 0;
  stub_pebble_tasks_set_current(task);
  return sys_accel_manager_data_subscribe(ACCEL_SAMPLING_25HZ, prv_noop_sample_handler, nullptr,
                                          task);
}

static AccelManagerState *prv_subscribe_on_new_timers(void) {
  return prv_subscribe_on(PebbleTask_SysWorkqHigh);
}

// Consumes the full batch in a subscription's buffer and returns its timestamp
static uint64_t prv_consume_timestamp(AccelManagerState *state) {
  uint64_t timestamp_ms;
  uint32_t generation;
  bool more;
  uint32_t num_samples = sys_accel_manager_get_num_samples(state, &timestamp_ms, &generation);
  sys_accel_manager_consume_samples(state, num_samples, generation, &more);
  return timestamp_ms;
}

// Consumes the full batch in a subscription's buffer and returns whether the next one is in
static bool prv_consume(AccelManagerState *state) {
  uint64_t timestamp_ms;
  uint32_t generation;
  bool more;
  uint32_t num_samples = sys_accel_manager_get_num_samples(state, &timestamp_ms, &generation);
  sys_accel_manager_consume_samples(state, num_samples, generation, &more);
  return more;
}

//! A subscriber with no buffer, or a batch size of 0, has its data dropped. Left in the shared
//! buffer, it would keep the buffer from emptying, and every other subscriber's timestamps would
//! wrap after 65 s
PBL_TEST(accel_manager, a_subscriber_without_a_buffer_doesnt_hold_back_timestamps) {
  prv_subscribe_on_new_timers();
  AccelManagerState *idle = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(idle, nullptr, 0);
  AccelRawData buffer[1];
  AccelManagerState *state = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(state, buffer, 1);
  const int num_samples = 70 * ACCEL_SAMPLING_25HZ;

  uint64_t timestamp_ms = 0;
  for (int i = 0; i < num_samples; i++) {
    prv_feed(1);
    timestamp_ms = prv_consume_timestamp(state);
  }

  pbl_test_assert_eq(timestamp_ms, (num_samples - 1) * (1000 / ACCEL_SAMPLING_25HZ));
}

//! A buffer change while an event is out posts no second event for the subscription
PBL_TEST(accel_manager, a_buffer_change_with_an_event_out_posts_no_second_event) {
  AccelRawData buffer[2];
  AccelRawData new_buffer[2];
  AccelManagerState *state = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(2);
  sys_accel_manager_set_sample_buffer(state, new_buffer, 2);

  prv_feed(2);

  pbl_test_assert_eq(s_posted_events, 1);
}

//! A consume from an old buffer's event keeps the new buffer's samples
PBL_TEST(accel_manager, a_consume_with_an_old_generation_keeps_the_new_samples) {
  AccelRawData buffer[2];
  AccelRawData new_buffer[2];
  AccelManagerState *state = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(2);
  uint64_t timestamp_ms;
  uint32_t old_generation;
  sys_accel_manager_get_num_samples(state, &timestamp_ms, &old_generation);
  sys_accel_manager_set_sample_buffer(state, new_buffer, 2);
  prv_feed(2);

  bool more;
  bool result = sys_accel_manager_consume_samples(state, 2, old_generation, &more);

  pbl_test_assert(result);
  uint32_t generation;
  uint32_t num_samples = sys_accel_manager_get_num_samples(state, &timestamp_ms, &generation);
  pbl_test_assert_eq(num_samples, 2);
}

//! A consume of 0 releases the event and keeps the samples, so the next full batch posts
PBL_TEST(accel_manager, a_consume_of_0_releases_the_event_and_keeps_the_samples) {
  AccelRawData buffer[3];
  AccelRawData new_buffer[3];
  AccelManagerState *state = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(state, buffer, 3);
  prv_feed(3);
  sys_accel_manager_set_sample_buffer(state, new_buffer, 3);
  prv_feed(1);
  uint64_t timestamp_ms;
  uint32_t generation;
  bool more;
  sys_accel_manager_get_num_samples(state, &timestamp_ms, &generation);
  sys_accel_manager_consume_samples(state, 0, generation, &more);

  prv_feed(2);

  pbl_test_assert_eq(s_posted_events, 2);
}

//! A batch already waiting goes to the running callback, without waiting on free queue space
PBL_TEST(accel_manager, a_consume_hands_a_waiting_batch_to_the_running_callback) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on(PebbleTask_SysWorkq);
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);

  bool result = prv_consume(state);

  pbl_test_assert(result);
  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
}

//! While the running callback has a batch, the driver posts no second event for it
PBL_TEST(accel_manager, a_waiting_batch_holds_off_the_next_event) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on(PebbleTask_SysWorkq);
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);
  prv_consume(state);

  prv_feed(2);

  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 1);
}

//! Once nothing is waiting, the consume releases the event and the next full batch posts one
PBL_TEST(accel_manager, a_consume_with_nothing_waiting_releases_the_event) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on(PebbleTask_SysWorkq);
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);
  prv_consume(state);
  bool result = prv_consume(state);
  pbl_test_assert(!result);

  prv_feed(2);

  pbl_test_assert_eq(fake_sys_work_count_callbacks(), 2);
}

//! A consume posts no other subscriber's event, since that could wait on their queue under the lock
PBL_TEST(accel_manager, a_consume_posts_no_other_subscribers_event) {
  AccelRawData buffer[2];
  AccelRawData other_buffer[2];
  AccelManagerState *other = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(other, other_buffer, 2);
  AccelManagerState *state = prv_subscribe_on(PebbleTask_SysWorkq);
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  s_new_timer_queue_full = true;
  prv_feed(2);
  s_new_timer_queue_full = false;

  prv_consume(state);

  pbl_test_assert_eq(s_posted_events, 0);
}

//! A SysWorkqHigh subscriber gets a waiting batch straight away too, not at the next driver batch
PBL_TEST(accel_manager, a_consume_on_new_timers_hands_over_a_waiting_batch) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);

  bool result = prv_consume(state);

  pbl_test_assert(result);
  pbl_test_assert_eq(s_posted_events, 1);
}

PBL_TEST(accel_manager, rotation_inverts_batched_samples) {
  AccelRawData buffer[1];
  uint64_t timestamp_ms;
  uint32_t generation;
  AccelManagerState *state = prv_subscribe_on_new_timers();

  sys_accel_manager_set_sample_buffer(state, buffer, 1);
  accel_manager_set_rotated(true);
  prv_feed_xyz(5, -7, 9);

  pbl_test_assert_eq(sys_accel_manager_get_num_samples(state, &timestamp_ms, &generation), 1);
  pbl_test_assert_eq(buffer[0].x, -5);
  pbl_test_assert_eq(buffer[0].y, 7);
  pbl_test_assert_eq(buffer[0].z, 9);
}

static void prv_report_shake(enum pbl_sensor_mod mod, int8_t direction) {
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = mod,
    .direction = direction,
  };

  pbl_sensor_report_event(ACCEL, &event);
}

static void prv_assert_last_shake(IMUCoordinateAxis axis, int32_t direction) {
  IMUCoordinateAxis last_axis;
  int32_t last_direction;

  accel_tap_unpack(s_last_shake, &last_axis, &last_direction);
  pbl_test_assert_eq(last_axis, axis);
  pbl_test_assert_eq(last_direction, direction);
}

PBL_TEST(accel_manager, rotation_inverts_shakes_on_x_and_y) {
  s_shake_count = 0;
  s_motion_backlight_count = 0;
  accel_manager_set_motion_backlight_enabled(true);
  pbl_test_assert(pbl_sensor_get_event(ACCEL, PBL_SENSOR_EVENT_SHAKE));

  prv_report_shake(PBL_SENSOR_MOD_Y, 1);
  pbl_test_assert_eq(s_shake_count, 1);
  pbl_test_assert_eq(s_motion_backlight_count, 1);
  prv_assert_last_shake(AXIS_Y, 1);

  accel_manager_set_rotated(true);
  prv_report_shake(PBL_SENSOR_MOD_Y, 1);
  prv_assert_last_shake(AXIS_Y, -1);

  prv_report_shake(PBL_SENSOR_MOD_X, -1);
  prv_assert_last_shake(AXIS_X, 1);

  prv_report_shake(PBL_SENSOR_MOD_Z, -1);
  prv_assert_last_shake(AXIS_Z, -1);
}

PBL_TEST(accel_manager, subscribers_enable_detection) {
  pbl_test_assert(!pbl_sensor_get_event(ACCEL, PBL_SENSOR_EVENT_SHAKE));
  pbl_test_assert(!pbl_sensor_get_event(ACCEL, PBL_SENSOR_EVENT_DOUBLE_TAP));

  accel_shake_chan.changed(pebble_task_wire_domain(PebbleTask_App), true);
  accel_double_tap_chan.changed(pebble_task_wire_domain(PebbleTask_Main), true);
  pbl_test_assert(pbl_sensor_get_event(ACCEL, PBL_SENSOR_EVENT_SHAKE));
  pbl_test_assert(pbl_sensor_get_event(ACCEL, PBL_SENSOR_EVENT_DOUBLE_TAP));

  // Shakes only reach the motion backlight while it is enabled
  s_motion_backlight_count = 0;
  prv_report_shake(PBL_SENSOR_MOD_X, 1);
  pbl_test_assert_eq(s_motion_backlight_count, 0);

  accel_shake_chan.changed(pebble_task_wire_domain(PebbleTask_App), false);
  accel_double_tap_chan.changed(pebble_task_wire_domain(PebbleTask_Main), false);
  pbl_test_assert(!pbl_sensor_get_event(ACCEL, PBL_SENSOR_EVENT_SHAKE));
  pbl_test_assert(!pbl_sensor_get_event(ACCEL, PBL_SENSOR_EVENT_DOUBLE_TAP));
}

//! Batches are stamped in uptime; subscribers get the wall clock
PBL_TEST(accel_manager, timestamps_are_on_the_wall_clock) {
  AccelRawData buffer[1];
  AccelManagerState *state = prv_subscribe_on_new_timers();

  sys_accel_manager_set_sample_buffer(state, buffer, 1);
  s_realtime_ms = 100000000;
  s_uptime_ms = 5000;
  s_now_us = 4960000;

  prv_feed(1);
  pbl_test_assert_eq(prv_consume_timestamp(state), 100000000 - 5000 + 4960);
  prv_feed(1);
  pbl_test_assert_eq(prv_consume_timestamp(state), 100000000 - 5000 + 5000);
}
