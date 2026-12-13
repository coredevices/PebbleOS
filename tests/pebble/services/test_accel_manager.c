/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/compiler.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <clar.h>
#include <fake_app_manager.h>
#include <fake_events.h>
#include <fake_pbl_malloc.h>
#include <fake_pebble_tasks.h>
#include <fake_sys_work.h>
#include <pebble/services/event_service.h>
#include <services/accel_manager/getafix_motion.h>

// helpers from accel manager
extern void test_accel_manager_get_subsample_info(AccelManagerState *state, uint16_t *num,
                                                  uint16_t *den, uint16_t *samps_per_update);
extern void test_accel_manager_reset(void);

// stub
void event_service_init(PebbleEventType type, EventServiceAddSubscriberCallback start_cb,
                        EventServiceRemoveSubscriberCallback stop_cb) {
}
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

static int prv_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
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

static int prv_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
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
    cl_assert_equal_i(s_device_lock_depth, 0);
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

void test_accel_manager__initialize(void) {
  cl_assert_equal_i(pbl_device_init(&s_fake_accel.dev), 0);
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

void test_accel_manager__cleanup(void) {
  accel_manager_set_rotated(false);
  (void)pbl_sensor_set_event(ACCEL, PBL_SENSOR_EVENT_SHAKE, false);
  test_accel_manager_reset();
  fake_sys_work_callbacks_cleanup();
}

static void prv_noop_sample_handler(void *context) {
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
        cl_assert(0);
    }
  }
}

static void prv_run_accel_test(int *sample_arr, int num_items) {
  PebbleTask tasks[] = {PebbleTask_KernelMain, PebbleTask_Worker, PebbleTask_App};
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

  //  make sure all sampling rates are what they should be
  for (int i = 0; i < num_items; i++) {
    stub_pebble_tasks_set_current(tasks[i]);

    uint16_t num, den, samps_per_update;
    test_accel_manager_get_subsample_info(sessions[i], &num, &den, &samps_per_update);

    if ((fastest_rate % sample_arr[i]) == 0) {
      // the current sample rate is a multiple of the rate we are running at
      cl_assert_equal_i(num, 1);
      cl_assert_equal_i(den, fastest_rate / sample_arr[i]);
      cl_assert_equal_i(samps_per_update, 1);
    } else {
      // the sample rate is not an even multiple of our fastest rate
      uint32_t gcd_of_rates = gcd(fastest_rate, sample_arr[i]);
      cl_assert_equal_i(num, sample_arr[i] / gcd_of_rates);
      cl_assert_equal_i(den, fastest_rate / gcd_of_rates);
      cl_assert_equal_i(samps_per_update, 1);
    }
  }

  cl_assert_equal_i(1000000 / s_sampling_interval_us, fastest_rate);
  cl_assert_equal_i(s_num_samples, 1);

  for (int i = 0; i < num_items; i++) {
    sys_accel_manager_data_unsubscribe(sessions[i]);
    stub_pebble_tasks_set_current(tasks[i]);
  }
}

void test_accel_manager__getafix_motion_preserves_register_steps(void) {
  const uint8_t sensitivity[] = {0, 10, 25, 40, 55, 70, 85, 100};
  const uint8_t expected[] = {28, 26, 22, 18, 14, 10, 6, 1};
  for (size_t i = 0; i < PBL_ARRAY_SIZE(sensitivity); ++i) {
    int64_t threshold = getafix_motion_threshold_mm_s2(sensitivity[i]);
    // Round to the nearest 4 g / 64 step as the LIS2DW12 does.
    cl_assert_equal_i((threshold * 320 + 98066) / 196133, expected[i]);
  }
}

// enumerate through all possible sampling rate combinations and confirm
// that the correct frequency is selected
void test_accel_manager__sensitivity_sets_the_shake_threshold(void) {
  accel_manager_update_sensitivity(100);
  cl_assert_equal_i(s_shake_threshold, 1000);
  accel_manager_update_sensitivity(0);
  cl_assert_equal_i(s_shake_threshold, 9000);
  accel_manager_update_sensitivity(50);
  cl_assert_equal_i(s_shake_threshold, 5000);
  accel_enable_high_sensitivity(true);
  cl_assert_equal_i(s_shake_threshold, 1000);
  accel_enable_high_sensitivity(false);
  cl_assert_equal_i(s_shake_threshold, 5000);
}

void test_accel_manager__high_sensitivity_gives_back_the_drivers_threshold(void) {
  s_shake_threshold = 4321;

  accel_enable_high_sensitivity(true);
  cl_assert_equal_i(s_shake_threshold, 1000);
  accel_enable_high_sensitivity(true);
  cl_assert_equal_i(s_shake_threshold, 1000);
  accel_enable_high_sensitivity(false);
  cl_assert_equal_i(s_shake_threshold, 4321);
}

void test_accel_manager__samples_round_to_the_nearest_mg(void) {
  AccelData data;

  /* 1 mg is 9.80665 mm/s2. */
  s_read_chans = s_chans_mms2;
  s_read_mg[0] = 5;
  s_read_mg[1] = -5;
  s_read_mg[2] = -4;
  cl_assert_equal_i(sys_accel_manager_peek(&data), 0);
  cl_assert_equal_i(data.x, 1);
  cl_assert_equal_i(data.y, -1);
  cl_assert_equal_i(data.z, 0);

  s_read_mg[0] = -9807;
  s_read_mg[1] = -14;
  s_read_mg[2] = -15;
  cl_assert_equal_i(sys_accel_manager_peek(&data), 0);
  cl_assert_equal_i(data.x, -1000);
  cl_assert_equal_i(data.y, -1);
  cl_assert_equal_i(data.z, -2);
}

void test_accel_manager__rotation_inverts_x_and_y(void) {
  AccelData data;

  s_read_mg[0] = 1;
  s_read_mg[1] = 2;
  s_read_mg[2] = 3;
  cl_assert_equal_i(sys_accel_manager_peek(&data), 0);
  cl_assert_equal_i(data.x, 1);
  cl_assert_equal_i(data.y, 2);
  cl_assert_equal_i(data.z, 3);

  accel_manager_set_rotated(true);
  cl_assert_equal_i(sys_accel_manager_peek(&data), 0);
  cl_assert_equal_i(data.x, -1);
  cl_assert_equal_i(data.y, -2);
  cl_assert_equal_i(data.z, 3);
  accel_manager_set_rotated(false);
}

void test_accel_manager__subscription_sampling_rates(void) {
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

void test_accel_manager__jitterfree(void) {
  // Force the fake accel to only support the 125hz sample rate.
  s_force_sampling_interval = true;
  s_sampling_interval_us = (1000000000 / 125000);

  AccelRawData fake_buf[1];

  AccelManagerState *state = sys_accel_manager_data_subscribe(
      ACCEL_SAMPLING_25HZ, prv_noop_sample_handler, nullptr, PebbleTask_KernelMain);
  uint32_t resulting_mhz = accel_manager_set_jitterfree_sampling_rate(state, 12500);
  sys_accel_manager_set_sample_buffer(state, fake_buf, PBL_ARRAY_SIZE(fake_buf));

  cl_assert_equal_i(resulting_mhz, 12500);

  uint16_t num, den, samples_per_update;
  test_accel_manager_get_subsample_info(state, &num, &den, &samples_per_update);

  cl_assert_equal_i(num, 1);
  cl_assert_equal_i(den, 10);
  cl_assert_equal_i(samples_per_update, PBL_ARRAY_SIZE(fake_buf));
}

void test_accel_manager__batched_samples(void) {
  AccelRawData fake_buf[30];

  stub_pebble_tasks_set_current(PebbleTask_KernelMain);
  AccelManagerState *main_session = sys_accel_manager_data_subscribe(
      ACCEL_SAMPLING_10HZ, prv_noop_sample_handler, nullptr, PebbleTask_KernelMain);
  sys_accel_manager_set_sample_buffer(main_session, fake_buf, 11);

  stub_pebble_tasks_set_current(PebbleTask_Worker);
  AccelManagerState *worker_session = sys_accel_manager_data_subscribe(
      ACCEL_SAMPLING_25HZ, prv_noop_sample_handler, nullptr, PebbleTask_KernelMain);
  sys_accel_manager_set_sample_buffer(worker_session, fake_buf, 22);

  cl_assert_equal_i(s_num_samples, 22);

  stub_pebble_tasks_set_current(PebbleTask_KernelMain);
  sys_accel_manager_set_sample_buffer(main_session, fake_buf, 3);
  cl_assert_equal_i(s_num_samples, 7); /* 300ms / (1000ms / 25 samps) */
}

// Data events
//////////////////////////////////////////

static uint64_t s_now_us;

// Feeds a sample in from the driver, in mg
static void prv_feed_xyz(int16_t x, int16_t y, int16_t z) {
  {
    uint8_t *frame = pbl_sensor_buf_alloc(ACCEL, nullptr);
    cl_assert(frame != nullptr);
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
      .interval_us = 1000000 / ACCEL_SAMPLING_25HZ,
    };

    pbl_sensor_report(ACCEL, &batch);
    s_now_us += 1000000 / ACCEL_SAMPLING_25HZ;
  }
}

// Feeds samples in from the driver, one sampling interval apart
static void prv_feed(int count) {
  for (int i = 0; i < count; i++) {
    prv_feed_xyz((int16_t)i, 0, 0);
  }
}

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
void test_accel_manager__a_subscriber_without_a_buffer_doesnt_hold_back_timestamps(void) {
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

  cl_assert_equal_i(timestamp_ms, (num_samples - 1) * (1000 / ACCEL_SAMPLING_25HZ));
}

//! A buffer change while an event is out posts no second event for the subscription
void test_accel_manager__a_buffer_change_with_an_event_out_posts_no_second_event(void) {
  AccelRawData buffer[2];
  AccelRawData new_buffer[2];
  AccelManagerState *state = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(2);
  sys_accel_manager_set_sample_buffer(state, new_buffer, 2);

  prv_feed(2);

  cl_assert_equal_i(s_posted_events, 1);
}

//! A consume from an old buffer's event keeps the new buffer's samples
void test_accel_manager__a_consume_with_an_old_generation_keeps_the_new_samples(void) {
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

  cl_assert(result);
  uint32_t generation;
  uint32_t num_samples = sys_accel_manager_get_num_samples(state, &timestamp_ms, &generation);
  cl_assert_equal_i(num_samples, 2);
}

//! A consume of 0 releases the event and keeps the samples, so the next full batch posts
void test_accel_manager__a_consume_of_0_releases_the_event_and_keeps_the_samples(void) {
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

  cl_assert_equal_i(s_posted_events, 2);
}

//! A batch already waiting goes to the running callback, without waiting on free queue space
void test_accel_manager__a_consume_hands_a_waiting_batch_to_the_running_callback(void) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on(PebbleTask_SysWorkq);
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);

  bool result = prv_consume(state);

  cl_assert(result);
  cl_assert_equal_i(fake_sys_work_count_callbacks(), 1);
}

//! While the running callback has a batch, the driver posts no second event for it
void test_accel_manager__a_waiting_batch_holds_off_the_next_event(void) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on(PebbleTask_SysWorkq);
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);
  prv_consume(state);

  prv_feed(2);

  cl_assert_equal_i(fake_sys_work_count_callbacks(), 1);
}

//! Once nothing is waiting, the consume releases the event and the next full batch posts one
void test_accel_manager__a_consume_with_nothing_waiting_releases_the_event(void) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on(PebbleTask_SysWorkq);
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);
  prv_consume(state);
  bool result = prv_consume(state);
  cl_assert(!result);

  prv_feed(2);

  cl_assert_equal_i(fake_sys_work_count_callbacks(), 2);
}

//! A consume posts no other subscriber's event, since that could wait on their queue under the lock
void test_accel_manager__a_consume_posts_no_other_subscribers_event(void) {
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

  cl_assert_equal_i(s_posted_events, 0);
}

//! A SysWorkqHigh subscriber gets a waiting batch straight away too, not at the next driver batch
void test_accel_manager__a_consume_on_new_timers_hands_over_a_waiting_batch(void) {
  AccelRawData buffer[2];
  AccelManagerState *state = prv_subscribe_on_new_timers();
  sys_accel_manager_set_sample_buffer(state, buffer, 2);
  prv_feed(4);

  bool result = prv_consume(state);

  cl_assert(result);
  cl_assert_equal_i(s_posted_events, 1);
}

void test_accel_manager__rotation_inverts_batched_samples(void) {
  AccelRawData buffer[1];
  uint64_t timestamp_ms;
  uint32_t generation;
  AccelManagerState *state = prv_subscribe_on_new_timers();

  sys_accel_manager_set_sample_buffer(state, buffer, 1);
  accel_manager_set_rotated(true);
  prv_feed_xyz(5, -7, 9);

  cl_assert_equal_i(sys_accel_manager_get_num_samples(state, &timestamp_ms, &generation), 1);
  cl_assert_equal_i(buffer[0].x, -5);
  cl_assert_equal_i(buffer[0].y, 7);
  cl_assert_equal_i(buffer[0].z, 9);
}

static void prv_report_shake(enum pbl_sensor_mod mod, int8_t direction) {
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = mod,
    .direction = direction,
  };

  pbl_sensor_report_event(ACCEL, &event);
}

void test_accel_manager__rotation_inverts_shakes_on_x_and_y(void) {
  PebbleEvent e;

  cl_assert_equal_i(pbl_sensor_set_event(ACCEL, PBL_SENSOR_EVENT_SHAKE, true), 0);

  prv_report_shake(PBL_SENSOR_MOD_Y, 1);
  e = fake_event_get_last();
  cl_assert_equal_i(e.type, PEBBLE_ACCEL_SHAKE_EVENT);
  cl_assert_equal_i(e.accel_tap.axis, AXIS_Y);
  cl_assert_equal_i(e.accel_tap.direction, 1);

  accel_manager_set_rotated(true);
  prv_report_shake(PBL_SENSOR_MOD_Y, 1);
  e = fake_event_get_last();
  cl_assert_equal_i(e.accel_tap.axis, AXIS_Y);
  cl_assert_equal_i(e.accel_tap.direction, -1);

  prv_report_shake(PBL_SENSOR_MOD_X, -1);
  e = fake_event_get_last();
  cl_assert_equal_i(e.accel_tap.axis, AXIS_X);
  cl_assert_equal_i(e.accel_tap.direction, 1);

  prv_report_shake(PBL_SENSOR_MOD_Z, -1);
  e = fake_event_get_last();
  cl_assert_equal_i(e.accel_tap.axis, AXIS_Z);
  cl_assert_equal_i(e.accel_tap.direction, -1);
}

//! Batches are stamped in uptime; subscribers get the wall clock
void test_accel_manager__timestamps_are_on_the_wall_clock(void) {
  AccelRawData buffer[1];
  AccelManagerState *state = prv_subscribe_on_new_timers();

  sys_accel_manager_set_sample_buffer(state, buffer, 1);
  s_realtime_ms = 100000000;
  s_uptime_ms = 5000;
  s_now_us = 4960000;

  prv_feed(1);
  cl_assert_equal_i(prv_consume_timestamp(state), 100000000 - 5000 + 4960);
  prv_feed(1);
  cl_assert_equal_i(prv_consume_timestamp(state), 100000000 - 5000 + 5000);
}
