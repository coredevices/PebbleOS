/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/syscall.h>

#include <pebble/core/event_loop.h>
#include <pebble/core/main_queue.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/core/task_domains.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/accel_manager.h>

#ifdef CONFIG_SENSOR_ACCEL
#include <errno.h>
#include <inttypes.h>

#include <pbl/analytics/analytics.h>
#include <pbl/drivers/sensor.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/sensing/sensing.h>
#include <pbl/util/bits.h>
#include <pbl/util/list.h>
#include <pbl/util/math.h>
#include <pbl/wire/wire.h>

#include <pebble/services/imu/units.h>
#include <pebble/services/vibe_pattern.h>
#include <pebble/syscall/syscall.h>

PBL_LOG_MODULE_DEFINE(service_accel_manager, CONFIG_SERVICE_ACCEL_MANAGER_LOG_LEVEL);

// Frames read from the sensing subsystem at a time
#define READ_CHUNK 8U

// Samples are read in mm/s2
#define SCALE_MM 1000U

// We create one of these for each data service subscriber
typedef struct AccelManagerState {
  ListNode list_node; // Entry into the s_data_subscribers linked list

  struct pbl_sensing_client client;
  //! The requested number of samples needed before calling data_cb_handler
  uint16_t samples_per_update;

  //! Which task we should call the data_cb_handler on
  PebbleTask task;
  pbl_work_call_fn_t data_cb_handler;
  void *data_cb_context;

  uint64_t timestamp_ms;    // timestamp of first item in the buffer
  AccelRawData *raw_buffer; // raw buffer allocated by subscriber
  uint16_t num_samples;     // number of samples in raw_buffer
  bool event_posted;        // True while a data event is queued or running
  uint32_t generation;      // bumped on every buffer change
} AccelManagerState;

//! List of all registered consumers of accel data. Points to AccelManagerState objects.
static ListNode *s_data_subscribers = nullptr;

//! Tasks subscribed to shakes, by PebbleTask bit. Used to turn off the feature when not in use.
static PebbleTaskBitset s_shake_tasks = 0;
//! Tasks subscribed to double taps, by PebbleTask bit. Used to turn off the feature when unused.
static PebbleTaskBitset s_double_tap_tasks = 0;

static void prv_shake_changed(const struct pbl_wire_domain *domain, bool subscribed);
static void prv_double_tap_changed(const struct pbl_wire_domain *domain, bool subscribed);

PBL_WIRE_USER_CHANNEL_DEFINE_TRACKED(accel_shake_chan, prv_shake_changed, &main_workq);
PBL_WIRE_USER_CHANNEL_DEFINE_TRACKED(accel_double_tap_chan, prv_double_tap_changed, &main_workq);
PBL_WIRE_CHANNEL_DEFINE(accel_motion_backlight_chan);

//! Client for shake and double tap events
static void prv_event_cb(struct pbl_sensing_client *client, const struct pbl_sensor_event *event);
static void prv_event_work(struct pbl_work *work);
static struct pbl_sensing_client s_event_client;

//! Events detected, published from a work item rather than from the sensing callback
#define EVENT_QUEUE_SIZE 4U
static struct pbl_sensor_event s_events[EVENT_QUEUE_SIZE];
static uint8_t s_events_first;
static uint8_t s_events_num;
static struct pbl_work s_event_work;

// Worn the other way up: X and Y point the other way.
static bool s_rotated;

//! Frames acquired, at the last analytics update
static uint32_t s_analytics_count;

//! Whether the kernel is subscribed to shake events for the motion backlight feature.
static bool s_motion_backlight_subscribed = false;

// Accel Idle
#define ACCEL_MAX_IDLE_DELTA 100
static AccelData s_last_analytics_position;
static AccelData s_last_accel_data;

//! Shake sensitivity set by the user preference, applied unless high sensitivity is on
static uint8_t s_shake_sensitivity_percent = 100;
static bool s_shake_sensitivity_set;
static bool s_shake_sensitivity_high;
//! The driver's threshold, restored after high sensitivity while no sensitivity is set
static int32_t s_shake_threshold_default;

uint32_t accel_manager_get_max_samples_per_update(void) {
  int32_t val = 0;

  if (pbl_sensor_attr_get(ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), PBL_SENSOR_ATTR_BATCH_MAX,
                          &val) != 0) {
    return 0;
  }

  return (uint32_t)val;
}

//! The shake threshold, in mm/s2, from the board's range at the sensitivity in use
static void prv_apply_shake_sensitivity(void) {
  int32_t percent = s_shake_sensitivity_high ? 100 : s_shake_sensitivity_percent;
  int32_t val = CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MAX -
                percent *
                    (CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MAX -
                     CONFIG_SERVICE_ACCEL_MANAGER_SHAKE_THRESHOLD_MIN) /
                    100;

  if (!s_shake_sensitivity_high && !s_shake_sensitivity_set) {
    val = s_shake_threshold_default;
  }

  (void)pbl_sensor_event_attr_set(ACCEL, PBL_SENSOR_EVENT_SHAKE, PBL_SENSOR_EVENT_ATTR_THRESHOLD,
                                  &val);
}

static void prv_rotate(int32_t mms2[3]) {
  if (s_rotated) {
    mms2[0] = -mms2[0];
    mms2[1] = -mms2[1];
  }
}

// mm/s2 to the mg of the app API, 1 mg being 9806.65 um/s2 = 196133 / 20
static int16_t prv_mg(int32_t mms2) {
  int64_t n = (int64_t)mms2 * 20000;

  return (int16_t)((n + (n < 0 ? -98066 : 98066)) / 196133);
}

//! Offset from uptime to the wall clock, in milliseconds
static int64_t prv_realtime_offset_ms(void) {
  return (int64_t)pbl_realtime_ms() - (int64_t)pbl_uptime_ms();
}

static void prv_update_events(void) {
  uint8_t events = 0U;

  if ((s_shake_tasks != 0) || s_motion_backlight_subscribed) {
    events |= PBL_BIT(PBL_SENSOR_EVENT_SHAKE);
  }
  if (s_double_tap_tasks != 0) {
    events |= PBL_BIT(PBL_SENSOR_EVENT_DOUBLE_TAP);
  }

  pbl_sensing_client_set_events(&s_event_client, events);
}

static void prv_set_task(PebbleTaskBitset *tasks, PebbleTask task, bool subscribed) {
  const PebbleTaskBitset bit = (PebbleTaskBitset)(1 << task);
  pbl_sensing_lock(ACCEL);
  if (subscribed) {
    *tasks |= bit;
  } else {
    *tasks &= (PebbleTaskBitset)~bit;
  }
  prv_update_events();
  pbl_sensing_unlock(ACCEL);
}

static void prv_shake_changed(const struct pbl_wire_domain *domain, bool subscribed) {
  const PebbleTask task = pebble_task_for_wire_domain(domain);
  PBL_LOG_DBG("%s subscribes to shakes: %d", pebble_task_get_name(task), subscribed);
  prv_set_task(&s_shake_tasks, task, subscribed);
}

static void prv_double_tap_changed(const struct pbl_wire_domain *domain, bool subscribed) {
  const PebbleTask task = pebble_task_for_wire_domain(domain);
  PBL_LOG_DBG("%s subscribes to double taps: %d", pebble_task_get_name(task), subscribed);
  prv_set_task(&s_double_tap_tasks, task, subscribed);
}

static bool prv_call_data_callback(AccelManagerState *state) {
  switch (state->task) {
    // Note: These calls may fail if the queue is full but when a new sample
    // becomes available from the driver, we will retry anyway
    case PebbleTask_App:
    case PebbleTask_Worker:
      return process_manager_try_call(state->task, state->data_cb_handler, state->data_cb_context);
    case PebbleTask_Main:
      return main_queue_try_call(state->data_cb_handler, state->data_cb_context);
    case PebbleTask_SysWorkq:
      return pbl_sys_work_call(state->data_cb_handler, state->data_cb_context);
    case PebbleTask_SysWorkqHigh:
      return pbl_sys_work_call_high(state->data_cb_handler, state->data_cb_context);
    default:
      pbl_panic(); // Unsupported task for the accel manager
  }
}

static void prv_update_analytics(void) {
  uint32_t count = pbl_sensing_count(ACCEL, PBL_SENSOR_ACCEL);

  PBL_ANALYTICS_ADD(accel_sample_count, count - s_analytics_count);
  s_analytics_count = count;
}

//! Fills the subscriber's buffer with the samples waiting for it
static void prv_fill(AccelManagerState *state) {
  int32_t mms2[READ_CHUNK][3];

  prv_update_analytics();

  while (state->raw_buffer != nullptr && state->num_samples < state->samples_per_update) {
    uint16_t max =
        (uint16_t)PBL_MIN((uint32_t)(state->samples_per_update - state->num_samples), READ_CHUNK);
    uint64_t timestamp_us;
    uint16_t n = pbl_sensing_read(&state->client, &mms2[0][0], max, &timestamp_us);

    if (n == 0U) {
      break;
    }

    if (state->num_samples == 0U) {
      state->timestamp_ms = prv_realtime_offset_ms() + timestamp_us / 1000U;
    }

    for (uint16_t i = 0U; i < n; i++) {
      prv_rotate(mms2[i]);
      state->raw_buffer[state->num_samples++] = (AccelRawData){
        .x = prv_mg(mms2[i][0]),
        .y = prv_mg(mms2[i][1]),
        .z = prv_mg(mms2[i][2]),
      };
    }

    s_last_accel_data.x = state->raw_buffer[state->num_samples - 1U].x;
    s_last_accel_data.y = state->raw_buffer[state->num_samples - 1U].y;
    s_last_accel_data.z = state->raw_buffer[state->num_samples - 1U].z;
  }
}

static void prv_arm(AccelManagerState *state) {
  uint16_t frames = 0U;

  if (state->raw_buffer != nullptr && !state->event_posted) {
    frames = state->samples_per_update - state->num_samples;
  }

  pbl_sensing_arm(&state->client, frames);
}

//! Called once the samples to fill the subscriber's buffer are in
static bool prv_notify(struct pbl_sensing_client *client) {
  AccelManagerState *state = client->user_data;

  prv_fill(state);

  if (state->num_samples < state->samples_per_update) {
    prv_arm(state);
    return true;
  }

  state->event_posted = prv_call_data_callback(state);
  if (!state->event_posted) {
    PBL_LOG_ERR("Failed to post accel event to task: 0x%x", (int)state->task);
  }

  return state->event_posted;
}

// Compute and return the device's delta position to help determine movement as idle.
static uint32_t prv_compute_delta_pos(AccelData *cur_pos, AccelData *last_pos) {
  return (abs(last_pos->x - cur_pos->x) + abs(last_pos->y - cur_pos->y) +
          abs(last_pos->z - cur_pos->z));
}

/*
 * Exported APIs
 */

void accel_manager_set_motion_backlight_enabled(bool enabled) {
  pbl_sensing_lock(ACCEL);
  s_motion_backlight_subscribed = enabled;
  prv_update_events();
  pbl_sensing_unlock(ACCEL);
}

// Update the motion sensitivity based on user preference (0-100%), where higher is more
// sensitive: a lower wake-up threshold, for the accelerometers that support it
void accel_manager_update_sensitivity(uint8_t sensitivity_percent) {
  pbl_sensing_lock(ACCEL);
  s_shake_sensitivity_percent = PBL_MIN(sensitivity_percent, 100);
  s_shake_sensitivity_set = true;
  prv_apply_shake_sensitivity();
  pbl_sensing_unlock(ACCEL);
}

void accel_manager_init(void) {
  pbl_work_init(&s_event_work, prv_event_work);
  s_event_client = (struct pbl_sensing_client){
    .sensor = ACCEL,
    .type = PBL_SENSOR_ACCEL,
    .scale = SCALE_MM,
    .event = prv_event_cb,
  };
  (void)pbl_sensing_client_add(&s_event_client);

// Apply saved motion sensitivity preference for Asterix/Obelix
#if defined(CONFIG_ACCEL_SENSITIVITY) && defined(CONFIG_SHELL_PREFS)
  extern uint8_t shell_prefs_get_motion_sensitivity(void);
  uint8_t saved_sensitivity = shell_prefs_get_motion_sensitivity();
  accel_manager_update_sensitivity(saved_sensitivity);
  PBL_LOG_DBG("Initialized motion sensitivity to %u percent", saved_sensitivity);
#endif
}

void accel_manager_set_rotated(bool rotated) {
  pbl_sensing_lock(ACCEL);
  s_rotated = rotated;
  pbl_sensing_unlock(ACCEL);
}

static void prv_make_accel_data(const int32_t mms2[3], uint64_t timestamp_ms,
                                AccelData *accel_data) {
  *accel_data = (AccelData){
    .x = prv_mg(mms2[0]),
    .y = prv_mg(mms2[1]),
    .z = prv_mg(mms2[2]),
    .timestamp = timestamp_ms,
    .did_vibrate = (sys_vibe_get_vibe_strength() != VIBE_STRENGTH_OFF)
  };
}

int accel_manager_peek(AccelData *accel_data) {
  PBL_ANALYTICS_ADD(accel_peek_count, 1);

  int32_t mms2[3];
  uint64_t timestamp_us;
  int result =
      pbl_sensor_read(ACCEL, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), SCALE_MM, mms2, &timestamp_us);
  if (result != 0) {
    return result;
  }

  pbl_sensing_lock(ACCEL);
  prv_rotate(mms2);
  prv_make_accel_data(mms2, prv_realtime_offset_ms() + timestamp_us / 1000, accel_data);
  s_last_accel_data = *accel_data;
  pbl_sensing_unlock(ACCEL);

  return 0;
}

bool accel_manager_is_supported_rate(AccelSamplingRate rate) {
  switch (rate) {
    case ACCEL_SAMPLING_10HZ:
    case ACCEL_SAMPLING_25HZ:
    case ACCEL_SAMPLING_50HZ:
    case ACCEL_SAMPLING_100HZ:
      return true;
    default:
      return false;
  }
}

AccelManagerState *accel_manager_data_subscribe(AccelSamplingRate rate,
                                                AccelDataReadyCallback data_cb, void *context,
                                                PebbleTask handler_task) {
  AccelManagerState *state;

  pbl_sensing_lock(ACCEL);
  {
    state = pbl_malloc_check(sizeof(AccelManagerState));
    *state = (AccelManagerState){
      .client =
          {
            .sensor = ACCEL,
            .type = PBL_SENSOR_ACCEL,
            .scale = SCALE_MM,
            .frequency_mhz = (uint32_t)rate * 1000U,
            .notify = prv_notify,
            .user_data = state,
          },
      .task = handler_task,
      .data_cb_handler = data_cb,
      .data_cb_context = context,
      .samples_per_update = accel_manager_get_max_samples_per_update(),
    };

    bool no_subscribers_before = (s_data_subscribers == nullptr);
    s_data_subscribers = list_insert_before(s_data_subscribers, &state->list_node);
    if (no_subscribers_before) {
      sys_vibe_history_start_collecting();
    }

    // Samples are dropped until the subscriber sets a buffer
    int ret = pbl_sensing_client_add(&state->client);
    if (ret != 0) {
      PBL_LOG_ERR("Could not add sensing client (%d)", ret);
    }
  }
  pbl_sensing_unlock(ACCEL);

  return state;
}

// Walks the subscriber list, which is short, to confirm the pointer is one we handed out.
// Caller must hold the sensing lock of the accelerometer.
static bool prv_state_is_valid_subscriber(const AccelManagerState *state) {
  if (state == nullptr) {
    return false;
  }
  for (ListNode *node = s_data_subscribers; node != nullptr; node = node->next) {
    if ((const AccelManagerState *)node == state) {
      return true;
    }
  }
  return false;
}

bool accel_manager_is_task_subscription(const AccelManagerState *state, PebbleTask task) {
  pbl_sensing_lock(ACCEL);
  bool valid = prv_state_is_valid_subscriber(state) && (state->task == task);
  pbl_sensing_unlock(ACCEL);
  if (!valid) {
    PBL_LOG_ERR("Rejecting unknown AccelManagerState %p", state);
  }

  return valid;
}

static void prv_remove_subscriber_locked(AccelManagerState *state) {
  pbl_sensing_client_remove(&state->client);
  list_remove(&state->list_node, &s_data_subscribers /* &head */, nullptr /* &tail */);
  pbl_free(state);

  if (!s_data_subscribers) {
    // If no one left using the data subscription, disable it
    sys_vibe_history_stop_collecting();
  }
}

bool accel_manager_data_unsubscribe(AccelManagerState *state) {
  bool event_outstanding;
  pbl_sensing_lock(ACCEL);
  {
    event_outstanding = state->event_posted;
    prv_remove_subscriber_locked(state);
  }
  pbl_sensing_unlock(ACCEL);
  return event_outstanding;
}

void accel_manager_remove_task_subscriptions(PebbleTask task) {
  pbl_sensing_lock(ACCEL);
  {
    ListNode *node = s_data_subscribers;
    while (node != nullptr) {
      ListNode *next = node->next;
      AccelManagerState *state = (AccelManagerState *)node;
      if (state->task == task) {
        prv_remove_subscriber_locked(state);
      }
      node = next;
    }
  }
  pbl_sensing_unlock(ACCEL);
}

int accel_manager_set_sampling_rate(AccelManagerState *state, AccelSamplingRate rate) {
  if (!accel_manager_is_supported_rate(rate)) {
    return -EINVAL;
  }

  pbl_sensing_client_set_frequency(&state->client, (uint32_t)rate * 1000U);

  return 0;
}

uint32_t accel_manager_set_jitterfree_sampling_rate(AccelManagerState *state,
                                                    uint32_t min_rate_mHz) {
  // HACK
  // We're dumb and don't support anything other than 12.5hz for jitter-free sampling. We chose
  // this rate because it divides evenly into all the native rates we support right now.
  // Supporting a wider range of jitter-free rates is harder due to dealing with all the potential
  // combinations of different subscribers asking for different rates.
  const uint32_t ONLY_SUPPORTED_JITTERFREE_RATE_MILLIHZ = 12500;
  PBL_ASSERTN(min_rate_mHz <= ONLY_SUPPORTED_JITTERFREE_RATE_MILLIHZ);

  pbl_sensing_client_set_frequency(&state->client, ONLY_SUPPORTED_JITTERFREE_RATE_MILLIHZ);

  return ONLY_SUPPORTED_JITTERFREE_RATE_MILLIHZ;
}

int accel_manager_set_sample_buffer(AccelManagerState *state, AccelRawData *buffer,
                                    uint32_t samples_per_update) {
  if (samples_per_update > accel_manager_get_max_samples_per_update()) {
    return -EINVAL;
  }

  pbl_sensing_lock(ACCEL);
  {
    state->raw_buffer = (samples_per_update > 0) ? buffer : nullptr;
    state->samples_per_update = samples_per_update;
    state->num_samples = 0;
    state->generation++;
    pbl_sensing_client_set_batch(&state->client,
                                 (state->raw_buffer != nullptr) ? samples_per_update : 0U);
    prv_arm(state);
  }
  pbl_sensing_unlock(ACCEL);

  return 0;
}

uint32_t accel_manager_get_num_samples(AccelManagerState *state, uint64_t *timestamp_ms,
                                       uint32_t *generation) {
  pbl_sensing_lock(ACCEL);

  uint32_t result = state->num_samples;
  *timestamp_ms = state->timestamp_ms;
  *generation = state->generation;

  pbl_sensing_unlock(ACCEL);
  return result;
}

bool accel_manager_consume_samples(AccelManagerState *state, uint32_t samples, uint32_t generation,
                                   bool *more) {
  bool success = true;
  pbl_sensing_lock(ACCEL);

  // Samples from a buffer that's been replaced, or none at all, leave the current buffer as it is
  if (generation == state->generation && samples > 0) {
    if (samples > state->num_samples) {
      PBL_LOG_ERR("Consuming more samples than exist %d vs %d!", (int)samples,
                  (int)state->num_samples);
      success = false;
    } else if (samples != state->num_samples) {
      PBL_LOG_DBG("Dropping %d accel samples", (int)(state->num_samples - samples));
      success = false;
    }
    state->num_samples = 0;
  }

  // Fill it again from the samples waiting
  prv_fill(state);
  // A batch that's already in goes to the running callback, so no event is posted for it
  *more = state->samples_per_update > 0 && state->num_samples >= state->samples_per_update;
  state->event_posted = *more;
  prv_arm(state);

  pbl_sensing_unlock(ACCEL);
  return success;
}

void accel_manager_enable(bool on) {
  pbl_sensing_suspend(ACCEL, !on);
}

void accel_manager_exit_low_power_mode(void) {
}

// Return true if we are "idle", defined as seeing no movement in the last hour.
bool accel_is_idle(void) {
  // It was idle recently, see if it's still idle. Note we avoid reading the accel hardware
  // again here to keep this call as lightweight as possible. Instead we are just comparing the last
  // read value with the value last captured by analytics (which does so on an hourly heartbeat).
  return (prv_compute_delta_pos(&s_last_accel_data, &s_last_analytics_position) <
          ACCEL_MAX_IDLE_DELTA);
}

// The accelerometer should issue a shake/tap event with any slight movements when stationary.
// This will allow the watch to immediately return to normal mode, and attempt to reconnect to
// the phone.
void accel_enable_high_sensitivity(bool high_sensitivity) {
  pbl_sensing_lock(ACCEL);
  if (high_sensitivity && !s_shake_sensitivity_high && !s_shake_sensitivity_set) {
    (void)pbl_sensor_event_attr_get(ACCEL, PBL_SENSOR_EVENT_SHAKE, PBL_SENSOR_EVENT_ATTR_THRESHOLD,
                                    &s_shake_threshold_default);
  }
  s_shake_sensitivity_high = high_sensitivity;
  prv_apply_shake_sensitivity();
  pbl_sensing_unlock(ACCEL);
}

/*
 * Events
 */

// Motor spin-down plus hardware shake-detection latency after the last vibe
// pulse during which a "shake" is almost certainly the motor, not the user.
// Also bridges the brief off-gaps between segments of a multi-pulse pattern.
#define ACCEL_VIBE_SHAKE_HOLDOFF_MS (500)

// The vibe motor mechanically trips the accel's hardware wake-up/tap
// interrupt. Ignore shake/tap events while the motor is on or just after it
// stopped so a vibrating notification doesn't self-trigger a shake action.
static bool prv_shake_caused_by_vibe(void) {
  if (vibes_get_vibe_strength() != VIBE_STRENGTH_OFF) {
    return true;
  }
  return vibes_get_time_since_last_vibe_ms() < ACCEL_VIBE_SHAKE_HOLDOFF_MS;
}

static void prv_shake_detected(IMUCoordinateAxis axis, int32_t direction) {
  if (prv_shake_caused_by_vibe()) {
    PBL_LOG_DBG("Ignoring vibe-induced shake");
    return;
  }

#ifdef CONFIG_SHELL_PREFS
  extern bool shell_prefs_get_accel_shake_log_info_enabled(void);
  if (shell_prefs_get_accel_shake_log_info_enabled()) {
    PBL_LOG_INFO("Shake detected; axis=%d, direction=%" PRId32, axis, direction);
  } else {
    PBL_LOG_DBG("Shake detected; axis=%d, direction=%" PRId32, axis, direction);
  }
#else
  PBL_LOG_DBG("Shake detected; axis=%d, direction=%" PRId32, axis, direction);
#endif

  pbl_wire_publish(&accel_shake_chan, accel_tap_pack(axis, direction));
  pbl_sensing_lock(ACCEL);
  const bool motion_backlight = s_motion_backlight_subscribed;
  pbl_sensing_unlock(ACCEL);
  if (motion_backlight) {
    pbl_wire_publish(&accel_motion_backlight_chan, accel_tap_pack(axis, direction));
  }

  PBL_ANALYTICS_ADD(accel_shake_count, 1);
}

static void prv_double_tap_detected(IMUCoordinateAxis axis, int32_t direction) {
  if (prv_shake_caused_by_vibe()) {
    PBL_LOG_DBG("Ignoring vibe-induced tap");
    return;
  }

  pbl_wire_publish(&accel_double_tap_chan, accel_tap_pack(axis, direction));

  PBL_ANALYTICS_ADD(accel_double_tap_count, 1);
}

static void prv_event_cb(struct pbl_sensing_client *client, const struct pbl_sensor_event *event) {
  if (s_events_num == EVENT_QUEUE_SIZE) {
    return;
  }

  s_events[(s_events_first + s_events_num) % EVENT_QUEUE_SIZE] = *event;
  s_events_num++;
  (void)pbl_work_submit(&pbl_sys_workq_high, &s_event_work);
}

static void prv_event_work(struct pbl_work *work) {
  for (;;) {
    struct pbl_sensor_event event;
    bool rotated;

    pbl_sensing_lock(ACCEL);
    if (s_events_num == 0U) {
      pbl_sensing_unlock(ACCEL);
      return;
    }
    event = s_events[s_events_first];
    s_events_first = (s_events_first + 1U) % EVENT_QUEUE_SIZE;
    s_events_num--;
    rotated = s_rotated;
    pbl_sensing_unlock(ACCEL);

    const IMUCoordinateAxis axis = (IMUCoordinateAxis)(event.mod - PBL_SENSOR_MOD_X);
    const int32_t direction = (rotated && axis != AXIS_Z) ? -event.direction : event.direction;

    switch (event.type) {
      case PBL_SENSOR_EVENT_SHAKE:
        prv_shake_detected(axis, direction);
        break;
      case PBL_SENSOR_EVENT_DOUBLE_TAP:
        prv_double_tap_detected(axis, direction);
        break;
      default:
        break;
    }
  }
}

PBL_SYSCALL(int, sys_accel_manager_peek, (OUT, AccelData *, accel_data)) {
  return accel_manager_peek(accel_data);
}

PBL_SYSCALL(AccelManagerState *, sys_accel_manager_data_subscribe, (VAL, AccelSamplingRate, rate),
            (VAL, AccelDataReadyCallback, data_cb), (VAL, void *, context),
            (VAL, PebbleTask, handler_task)) {
  // Callbacks on Main or the system work queues would run user code privileged
  if (from_user) {
    if (data_cb == nullptr) {
      pbl_syscall_fail();
    }
    handler_task = pebble_task_get_current();

    if (!accel_manager_is_supported_rate(rate)) {
      rate = ACCEL_SAMPLING_25HZ;
    }
  }

  return accel_manager_data_subscribe(rate, data_cb, context, handler_task);
}

PBL_SYSCALL(bool, sys_accel_manager_data_unsubscribe, (VAL, AccelManagerState *, state)) {
  if (from_user && !accel_manager_is_task_subscription(state, pebble_task_get_current())) {
    pbl_syscall_fail();
  }

  return accel_manager_data_unsubscribe(state);
}

PBL_SYSCALL(int, sys_accel_manager_set_sampling_rate, (VAL, AccelManagerState *, state),
            (VAL, AccelSamplingRate, rate)) {
  if (from_user && !accel_manager_is_task_subscription(state, pebble_task_get_current())) {
    pbl_syscall_fail();
  }

  return (accel_manager_set_sampling_rate(state, rate) == 0) ? 0 : -1;
}

PBL_SYSCALL(int, sys_accel_manager_set_sample_buffer, (VAL, AccelManagerState *, state),
            (VAL, AccelRawData *, buffer), (VAL, uint32_t, samples_per_update)) {
  if (from_user) {
    if (!accel_manager_is_task_subscription(state, pebble_task_get_current())) {
      pbl_syscall_fail();
    }

    // A batch size of 0 never writes the buffer, so it's neither checked nor kept
    if (samples_per_update > 0 &&
        samples_per_update <= accel_manager_get_max_samples_per_update()) {
      pbl_syscall_verify_user(buffer, samples_per_update * sizeof(AccelRawData));
    }
  }

  return (accel_manager_set_sample_buffer(state, buffer, samples_per_update) == 0) ? 0 : -1;
}

PBL_SYSCALL(uint32_t, sys_accel_manager_get_max_samples_per_update) {
  return accel_manager_get_max_samples_per_update();
}

PBL_SYSCALL(uint32_t, sys_accel_manager_get_num_samples, (VAL, AccelManagerState *, state),
            (OUT, uint64_t *, timestamp_ms), (OUT, uint32_t *, generation)) {
  if (from_user && !accel_manager_is_task_subscription(state, pebble_task_get_current())) {
    pbl_syscall_fail();
  }

  return accel_manager_get_num_samples(state, timestamp_ms, generation);
}

PBL_SYSCALL(bool, sys_accel_manager_consume_samples, (VAL, AccelManagerState *, state),
            (VAL, uint32_t, samples), (VAL, uint32_t, generation), (OUT, bool *, more)) {
  if (from_user && !accel_manager_is_task_subscription(state, pebble_task_get_current())) {
    pbl_syscall_fail();
  }

  return accel_manager_consume_samples(state, samples, generation, more);
}

#if UNITTEST
/*
 * Helper routines strictly for unit tests
 */

struct pbl_sensing_client *test_accel_manager_get_client(AccelManagerState *state) {
  return &state->client;
}

void test_accel_manager_reset(void) {
  AccelManagerState *state = (AccelManagerState *)s_data_subscribers;
  while (state) {
    AccelManagerState *free_state = state;
    state = (AccelManagerState *)state->list_node.next;
    pbl_sensing_client_remove(&free_state->client);
    pbl_free(free_state);
  }
  pbl_sensing_client_remove(&s_event_client);
  pbl_sensing_suspend(ACCEL, false);
  s_data_subscribers = nullptr;
  s_shake_tasks = 0;
  s_double_tap_tasks = 0;
  s_motion_backlight_subscribed = false;
  s_shake_sensitivity_percent = 100;
  s_shake_sensitivity_set = false;
  s_shake_sensitivity_high = false;
  s_rotated = false;
  s_events_first = 0U;
  s_events_num = 0U;
}

#endif
#else  // !CONFIG_SENSOR_ACCEL
PBL_WIRE_USER_CHANNEL_DEFINE(accel_shake_chan);
PBL_WIRE_USER_CHANNEL_DEFINE(accel_double_tap_chan);
PBL_WIRE_CHANNEL_DEFINE(accel_motion_backlight_chan);

void accel_manager_set_rotated(bool rotated) {
}

void accel_manager_set_motion_backlight_enabled(bool enabled) {
}

void accel_manager_update_sensitivity(uint8_t sensitivity_percent) {
}

void accel_manager_init(void) {
}

PBL_SYSCALL(int, sys_accel_manager_peek, (OUT, AccelData *, accel_data)) {
  return -1;
}

PBL_SYSCALL(AccelManagerState *, sys_accel_manager_data_subscribe, (VAL, AccelSamplingRate, rate),
            (VAL, AccelDataReadyCallback, data_cb), (VAL, void *, context),
            (VAL, PebbleTask, handler_task)) {
  return nullptr;
}

PBL_SYSCALL(bool, sys_accel_manager_data_unsubscribe, (VAL, AccelManagerState *, state)) {
  return false;
}

void accel_manager_remove_task_subscriptions(PebbleTask task) {
}

PBL_SYSCALL(int, sys_accel_manager_set_sampling_rate, (VAL, AccelManagerState *, state),
            (VAL, AccelSamplingRate, rate)) {
  return -1;
}

uint32_t accel_manager_set_jitterfree_sampling_rate(AccelManagerState *state,
                                                    uint32_t min_rate_mHz) {
  return 0;
}

PBL_SYSCALL(int, sys_accel_manager_set_sample_buffer, (VAL, AccelManagerState *, state),
            (VAL, AccelRawData *, buffer), (VAL, uint32_t, samples_per_update)) {
  return -1;
}

PBL_SYSCALL(uint32_t, sys_accel_manager_get_max_samples_per_update) {
  return 0;
}

PBL_SYSCALL(uint32_t, sys_accel_manager_get_num_samples, (VAL, AccelManagerState *, state),
            (OUT, uint64_t *, timestamp_ms), (OUT, uint32_t *, generation)) {
  *timestamp_ms = 0;
  *generation = 0;
  return 0;
}

PBL_SYSCALL(bool, sys_accel_manager_consume_samples, (VAL, AccelManagerState *, state),
            (VAL, uint32_t, samples), (VAL, uint32_t, generation), (OUT, bool *, more)) {
  *more = false;
  return false;
}

void accel_manager_enable(bool on) {
}

void accel_manager_exit_low_power_mode(void) {
}

bool accel_is_idle(void) {
  return true;
}

void accel_enable_high_sensitivity(bool high_sensitivity) {
}
#endif // CONFIG_SENSOR_ACCEL
