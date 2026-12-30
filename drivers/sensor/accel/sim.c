/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#define FRAME_SIZE 6U

static const struct pbl_sensor_chan s_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 196133, 20, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 196133, 20, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 196133, 20, -6, 0),
};

static uint32_t s_sampling_interval_ms;
static int32_t s_latency_us = PBL_SENSOR_LATENCY_NONE;

static struct pbl_accel_sim_sample s_queue[PBL_ACCEL_SIM_QUEUE_SIZE];
static size_t s_queue_read;
static size_t s_queue_count;
static struct pbl_accel_sim_sample s_latest;

static bool s_timer_running;
static struct pbl_delayed_work s_timer;

static void prv_put_frame(uint8_t *frame) {
  pbl_put_le16((uint16_t)s_latest.x, &frame[0]);
  pbl_put_le16((uint16_t)s_latest.y, &frame[2]);
  pbl_put_le16((uint16_t)s_latest.z, &frame[4]);
}

static void prv_stop_timer(void) {
  s_timer_running = false;
  pbl_delayed_work_cancel(&s_timer);
}

static bool prv_streaming(void) {
  return s_latency_us >= 0 && s_sampling_interval_ms > 0U;
}

// Fed samples are consumed a tick apart while not sampling
static uint32_t prv_period_ms(void) {
  return PBL_MAX(s_sampling_interval_ms, 1U);
}

static void prv_start_timer(void) {
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_timer, PBL_MSEC(prv_period_ms()));
  s_timer_running = true;
}

static void prv_update_timer(void) {
  if (prv_streaming() || s_queue_count > 0U) {
    prv_start_timer();
  } else {
    prv_stop_timer();
  }
}

static void prv_timer_fn(struct pbl_work *work) {
  const struct pbl_sensor *sensor = SIM_ACCEL;
  uint8_t *frame;

  pbl_sensor_lock(sensor);

  if (s_queue_count > 0U) {
    s_latest = s_queue[s_queue_read];
    s_queue_read = (s_queue_read + 1U) % PBL_ACCEL_SIM_QUEUE_SIZE;
    s_queue_count--;
  }

  if (prv_streaming()) {
    frame = pbl_sensor_buf_alloc(sensor, nullptr);
    if (frame != nullptr) {
      prv_put_frame(frame);
      const struct pbl_sensor_batch batch = {
        .data = frame,
        .chans = s_chans,
        .num_chans = PBL_ARRAY_SIZE(s_chans),
        .stride = FRAME_SIZE,
        .num_frames = 1U,
        .timestamp_us = pbl_uptime_us(),
        .interval_us = s_sampling_interval_ms * 1000U,
      };

      pbl_sensor_report(sensor, &batch);
    }
  }

  if (!prv_streaming() && s_queue_count == 0U) {
    prv_stop_timer();
  } else if (s_timer_running && !pbl_delayed_work_is_pending(&s_timer)) {
    pbl_delayed_work_schedule_next(&s_timer, pbl_ms_to_ticks(prv_period_ms()));
  }

  pbl_sensor_unlock(sensor);
}

size_t pbl_accel_sim_feed(const struct pbl_sensor *sensor,
                          const struct pbl_accel_sim_sample *samples, size_t count) {
  pbl_sensor_lock(sensor);

  count = PBL_MIN(count, PBL_ACCEL_SIM_QUEUE_SIZE - s_queue_count);
  for (size_t i = 0U; i < count; i++) {
    s_queue[(s_queue_read + s_queue_count) % PBL_ACCEL_SIM_QUEUE_SIZE] = samples[i];
    s_queue_count++;
  }

  if (!s_timer_running && s_queue_count > 0U) {
    prv_start_timer();
  }

  pbl_sensor_unlock(sensor);

  return count;
}

void pbl_accel_sim_flush(const struct pbl_sensor *sensor) {
  pbl_sensor_lock(sensor);
  s_queue_count = 0U;
  pbl_sensor_unlock(sensor);
}

void pbl_accel_sim_report_event(const struct pbl_sensor *sensor,
                                const struct pbl_sensor_event *event) {
  struct pbl_sensor_event detected = *event;

  detected.timestamp_us = pbl_uptime_us();
  pbl_sensor_report_event(sensor, &detected);
}

static int prv_init(const struct pbl_sensor *sensor) {
  s_latest = (struct pbl_accel_sim_sample){.x = 0, .y = 0, .z = -1000};
  s_queue_count = 0U;
  pbl_delayed_work_init(&s_timer, prv_timer_fn);

  return 0;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  prv_put_frame(frame->data);
  frame->chans = s_chans;
  frame->num_chans = PBL_ARRAY_SIZE(s_chans);
  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (*val < 0) {
        return -EINVAL;
      }
      // Saturates at one sample per millisecond
      s_sampling_interval_ms = (*val > 0) ? PBL_MAX(pbl_sensor_mhz_to_us(*val) / 1000U, 1U) : 0U;
      prv_update_timer();
      *val = pbl_sensor_us_to_mhz(s_sampling_interval_ms * 1000U);
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      // One frame per interval, whatever the latency
      *val = (*val < 0) ? PBL_SENSOR_LATENCY_NONE : 0;
      s_latency_us = *val;
      prv_update_timer();
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = pbl_sensor_us_to_mhz(s_sampling_interval_ms * 1000U);
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = s_latency_us;
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = (int32_t)PBL_ACCEL_SIM_QUEUE_SIZE;
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  return 0;
}

static int32_t s_shake_threshold;

static int prv_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  s_shake_threshold = PBL_MAX(*val, 0);
  *val = s_shake_threshold;

  return 0;
}

static int prv_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  if (type != PBL_SENSOR_EVENT_SHAKE || attr != PBL_SENSOR_EVENT_ATTR_THRESHOLD) {
    return -ENOTSUP;
  }

  *val = s_shake_threshold;

  return 0;
}

static const struct pbl_sensor_ops s_ops = {
  .init = prv_init,
  .read = prv_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .set_event = prv_set_event,
  .event_attr_set = prv_event_attr_set,
  .event_attr_get = prv_event_attr_get,
};

PBL_SENSOR_STREAM_STATE_DEFINE(pbl_accel_sim, 2, FRAME_SIZE);
const struct pbl_sensor pbl_accel_sim =
    PBL_SENSOR_INIT(pbl_accel_sim, "accel", nullptr, &s_ops, s_chans,
                    PBL_BIT(PBL_SENSOR_EVENT_SHAKE) | PBL_BIT(PBL_SENSOR_EVENT_DOUBLE_TAP),
                    PBL_SENSOR_MOUNT_IDENTITY);
PBL_DEVICE_REGISTER(pbl_accel_sim, &pbl_accel_sim.dev);
