/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/irq.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_sensor, CONFIG_DRIVER_SENSOR_LOG_LEVEL);
PBL_DEVICE_CLASS_DEFINE(pbl_sensor_class, "sensor");

enum pbl_sensor__owner {
  OWNER_FREE,
  OWNER_DRIVER,
  OWNER_QUEUED,
  OWNER_LISTENER,
  OWNER_HELD,
};

static struct pbl_sensor_buf *prv_buf(const struct pbl_sensor *sensor, const uint8_t *data) {
  struct pbl_sensor_state *state = sensor->state;
  uintptr_t offset = (uintptr_t)(data - state->data);
  uint32_t idx = offset / state->buf_size;

  PBL_ASSERTN(data >= state->data && idx < state->num_bufs);

  return &state->bufs[idx];
}

/* Called with interrupts locked. A driver left without buffers is told from the work queue. */
static void prv_free(const struct pbl_sensor *sensor, struct pbl_sensor_buf *buf) {
  struct pbl_sensor_state *state = sensor->state;

  buf->owner = OWNER_FREE;
  if (state->starved) {
    (void)pbl_work_submit(&pbl_sys_workq_high, &state->work);
  }
}

static const struct pbl_sensor_listener *prv_listener(struct pbl_sensor_state *state) {
  const struct pbl_sensor_listener *listener;

  pbl_irq_lock();
  listener = state->listener;
  pbl_irq_unlock();

  return listener;
}

static struct pbl_sensor_buf *prv_next_queued(struct pbl_sensor_state *state) {
  struct pbl_sensor_buf *next = nullptr;

  pbl_irq_lock();
  for (uint8_t i = 0U; i < state->num_bufs; i++) {
    struct pbl_sensor_buf *buf = &state->bufs[i];

    if (buf->owner == OWNER_QUEUED && (next == nullptr || (int32_t)(buf->seq - next->seq) < 0)) {
      next = buf;
    }
  }
  if (next != nullptr) {
    next->owner = OWNER_LISTENER;
  }
  pbl_irq_unlock();

  return next;
}

static bool prv_next_event(struct pbl_sensor_state *state, struct pbl_sensor_event *event) {
  bool found = false;

  pbl_irq_lock();
  if (state->evq_num > 0U) {
    *event = state->evq[state->evq_first];
    state->evq_first = (state->evq_first + 1U) % PBL_SENSOR_EVENT_QUEUE_SIZE;
    state->evq_num--;
    found = true;
  }
  pbl_irq_unlock();

  return found;
}

static void prv_work(struct pbl_work *work) {
  struct pbl_sensor_state *state = PBL_CONTAINER_OF(work, struct pbl_sensor_state, work);
  const struct pbl_sensor *sensor = state->sensor;
  const struct pbl_sensor_listener *listener;
  struct pbl_sensor_event event;
  struct pbl_sensor_buf *buf;
  bool starved;

  while ((buf = prv_next_queued(state)) != nullptr) {
    listener = prv_listener(state);
    if (listener != nullptr && listener->batch != nullptr) {
      listener->batch(sensor, &buf->batch, listener->user_data);
    }

    pbl_irq_lock();
    if (buf->owner == OWNER_LISTENER) {
      buf->owner = OWNER_FREE;
    }
    pbl_irq_unlock();
  }

  while (prv_next_event(state, &event)) {
    listener = prv_listener(state);
    if (listener != nullptr && listener->event != nullptr) {
      listener->event(sensor, &event, listener->user_data);
    }
  }

  pbl_irq_lock();
  starved = state->starved;
  state->starved = false;
  pbl_irq_unlock();

  if (starved && sensor->ops->buf_ready != nullptr) {
    pbl_sensor_lock(sensor);
    sensor->ops->buf_ready(sensor);
    pbl_sensor_unlock(sensor);
  }
}

int pbl_sensor_dev_init(const struct pbl_device *dev) {
  const struct pbl_sensor *sensor = PBL_CONTAINER_OF(dev, const struct pbl_sensor, dev);
  struct pbl_sensor_state *state = sensor->state;
  int ret = 0;

  state->sensor = sensor;
  pbl_work_init(&state->work, prv_work);

  if (sensor->ops->init != nullptr) {
    pbl_sensor_lock(sensor);
    ret = sensor->ops->init(sensor);
    pbl_sensor_unlock(sensor);
  }

  return ret;
}

void pbl_sensor_lock(const struct pbl_sensor *sensor) {
  pbl_mutex_lock(&sensor->state->lock, PBL_FOREVER);
}

void pbl_sensor_unlock(const struct pbl_sensor *sensor) {
  pbl_mutex_unlock(&sensor->state->lock);
}

static int32_t prv_raw(const uint8_t *p, uint8_t format) {
  switch (format) {
    case PBL_SENSOR_FMT_S8:
      return (int8_t)p[0];
    case PBL_SENSOR_FMT_S16_LE:
      return (int16_t)pbl_get_le16(p);
    case PBL_SENSOR_FMT_S16_BE:
      return (int16_t)pbl_get_be16(p);
    case PBL_SENSOR_FMT_U16_LE:
      return pbl_get_le16(p);
    case PBL_SENSOR_FMT_U16_BE:
      return pbl_get_be16(p);
    case PBL_SENSOR_FMT_S24_LE:
      return pbl_sign_extend(pbl_get_le24(p), 24);
    case PBL_SENSOR_FMT_U24_LE:
      return (int32_t)pbl_get_le24(p);
    case PBL_SENSOR_FMT_S32_LE:
      return (int32_t)pbl_get_le32(p);
    default:
      return 0;
  }
}

static const uint32_t s_pow10[] = {
  1U, 10U, 100U, 1000U, 10000U, 100000U, 1000000U, 10000000U, 100000000U, 1000000000U,
};

static int prv_scale_exp(uint32_t scale) {
  for (int e = 0; e < (int)PBL_ARRAY_SIZE(s_pow10); e++) {
    if (s_pow10[e] == scale) {
      return e;
    }
  }

  return -EINVAL;
}

static int32_t prv_saturate(int64_t v, bool *sat) {
  if (PBL_UNLIKELY(v > INT32_MAX)) {
    *sat = true;
    return INT32_MAX;
  }

  if (PBL_UNLIKELY(v < INT32_MIN)) {
    *sat = true;
    return INT32_MIN;
  }

  return (int32_t)v;
}

/* Converts raw values of a channel to the SI unit times 10^scale_exp, with one division. */
struct prv_conv {
  int32_t num;
  int64_t add;
  int64_t div;
  int64_t half;
  int shift;
};

static void prv_conv_init(struct prv_conv *conv, const struct pbl_sensor_chan *chan,
                          int scale_exp) {
  conv->shift = scale_exp + chan->scale_exp;
  conv->num = chan->scale_num;
  conv->add = (int64_t)chan->bias * chan->scale_den;
  conv->div = (int64_t)chan->scale_den * (conv->shift < 0 ? s_pow10[-conv->shift] : 1U);
  conv->half = conv->div / 2;
}

static int64_t prv_div_round(int64_t v, int64_t div, int64_t half) {
  return (v + (v < 0 ? -half : half)) / div;
}

/* Scaling up: the whole part and the remainder separately, so neither overflows. */
static PBL_NOINLINE int32_t prv_convert_up(const struct prv_conv *conv, int64_t v, bool *sat) {
  int64_t whole = v / conv->div;
  int64_t rem = v % conv->div;
  int shift = conv->shift;

  /* Past 10^9, the first 9 digits of the remainder become the whole part. */
  if (shift >= (int)PBL_ARRAY_SIZE(s_pow10)) {
    if (whole != 0) {
      *sat = true;
      return (whole < 0) ? INT32_MIN : INT32_MAX;
    }

    rem *= s_pow10[PBL_ARRAY_SIZE(s_pow10) - 1U];
    whole = rem / conv->div;
    rem %= conv->div;
    shift -= (int)PBL_ARRAY_SIZE(s_pow10) - 1;
  }

  whole = prv_saturate(whole, sat) * (int64_t)s_pow10[shift];
  rem = prv_div_round(rem * s_pow10[shift], conv->div, conv->half);

  return prv_saturate(whole + rem, sat);
}

static inline int32_t prv_convert(const struct prv_conv *conv, int32_t raw, bool *sat) {
  int64_t v = (int64_t)raw * conv->num + conv->add;

  if (PBL_LIKELY(conv->shift <= 0)) {
    return prv_saturate(prv_div_round(v, conv->div, conv->half), sat);
  }

  return prv_convert_up(conv, v, sat);
}

static bool prv_is_axis(uint8_t mod) {
  return mod >= PBL_SENSOR_MOD_X && mod <= PBL_SENSOR_MOD_Z;
}

static uint8_t prv_axis(uint8_t mod) {
  return mod - PBL_SENSOR_MOD_X;
}

static bool prv_is_vector(uint8_t type) {
  return pbl_sensor_num_values(PBL_SENSOR_SPEC(type)) == 3U;
}

/*
 * The channels of @p spec in @p batch, in the sensor frame: the 3 axes of a whole vector, or the
 * one channel otherwise. Returns their number, or -ENOENT.
 */
static int prv_find(const struct pbl_sensor_batch *batch, struct pbl_sensor_chan_spec spec,
                    const struct pbl_sensor_chan *chans[3]) {
  uint8_t n = pbl_sensor_num_values(spec);

  if (prv_is_vector(spec.type) && spec.mod != PBL_SENSOR_MOD_NONE && !prv_is_axis(spec.mod)) {
    return -ENOENT;
  }

  chans[0] = chans[1] = chans[2] = nullptr;
  for (uint8_t i = 0U; i < batch->num_chans; i++) {
    const struct pbl_sensor_chan *chan = &batch->chans[i];

    if (chan->type != spec.type || chan->idx != spec.idx) {
      continue;
    }

    if (n == 3U && prv_is_axis(chan->mod)) {
      chans[prv_axis(chan->mod)] = chan;
    } else if (n == 1U && chan->mod == spec.mod) {
      chans[0] = chan;
    }
  }

  for (uint8_t i = 0U; i < n; i++) {
    if (chans[i] == nullptr) {
      return -ENOENT;
    }
  }

  return n;
}

/* Walks the frames of a batch holding a type. */
struct prv_iter {
  const struct pbl_sensor_batch *batch;
  uint8_t type;
  uint16_t idx;
  uint16_t pos;
};

static const uint8_t *prv_next(struct prv_iter *it, uint64_t *timestamp_us) {
  const struct pbl_sensor_batch *batch = it->batch;

  if (batch->next_frame != nullptr) {
    return batch->next_frame(batch, it->type, &it->pos, timestamp_us);
  }

  if (it->idx >= batch->num_frames) {
    return nullptr;
  }

  *timestamp_us =
      batch->timestamp_us - (uint64_t)(batch->num_frames - 1U - it->idx) * batch->interval_us;

  return batch->data + (uint32_t)it->idx++ * batch->stride;
}

/* Positions @p it at frame @p first, with @p count frames to go from there. */
static int prv_seek(struct prv_iter *it, const struct pbl_sensor_batch *batch, uint8_t type,
                    uint16_t first, uint16_t count) {
  uint64_t timestamp_us;

  *it = (struct prv_iter){.batch = batch, .type = type};

  if (batch->next_frame == nullptr) {
    if ((uint32_t)first + count > batch->num_frames) {
      return -EINVAL;
    }
    it->idx = first;
    return 0;
  }

  for (uint16_t f = 0U; f < first; f++) {
    if (prv_next(it, &timestamp_us) == nullptr) {
      return -EINVAL;
    }
  }

  return 0;
}

static inline const uint8_t *prv_frame(struct prv_iter *it) {
  uint64_t timestamp_us;

  if (PBL_LIKELY(it->batch->next_frame == nullptr)) {
    return it->batch->data + (uint32_t)it->idx++ * it->batch->stride;
  }

  return prv_next(it, &timestamp_us);
}

const struct pbl_sensor *pbl_sensor_next(const struct pbl_sensor *prev) {
  const struct pbl_device *dev;
  bool found = prev == nullptr;

  PBL_DEVICE_CLASS_FOREACH(&pbl_sensor_class, dev) {
    const struct pbl_sensor *sensor = PBL_CONTAINER_OF(dev, const struct pbl_sensor, dev);

    if (found) {
      return sensor;
    }

    found = sensor == prev;
  }

  return nullptr;
}

bool pbl_sensor_is_ready(const struct pbl_sensor *sensor) {
  return pbl_device_is_ready(&sensor->dev);
}

const char *pbl_sensor_get_name(const struct pbl_sensor *sensor) {
  return pbl_device_name(&sensor->dev);
}

bool pbl_sensor_has_type(const struct pbl_sensor *sensor, enum pbl_sensor_type type) {
  for (uint8_t i = 0U; i < sensor->num_chans; i++) {
    if (sensor->chans[i].type == type) {
      return true;
    }
  }

  return false;
}

const struct pbl_sensor_chan *pbl_sensor_get_chans(const struct pbl_sensor *sensor, uint8_t *num) {
  *num = sensor->num_chans;

  return sensor->chans;
}

bool pbl_sensor_has_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type) {
  return (sensor->events & PBL_BIT(type)) != 0U;
}

uint16_t pbl_sensor_num_frames(const struct pbl_sensor_batch *batch, enum pbl_sensor_type type) {
  struct prv_iter it = {.batch = batch, .type = type};
  uint64_t timestamp_us;
  uint16_t num = 0U;

  if (batch->next_frame == nullptr) {
    return batch->num_frames;
  }

  while (prv_next(&it, &timestamp_us) != nullptr) {
    num++;
  }

  return num;
}

uint64_t pbl_sensor_frame_time(const struct pbl_sensor_batch *batch, enum pbl_sensor_type type,
                               uint16_t i) {
  struct prv_iter it = {.batch = batch, .type = type};
  uint64_t timestamp_us = batch->timestamp_us;

  if (batch->next_frame == nullptr) {
    it.idx = i;
    (void)prv_next(&it, &timestamp_us);
    return timestamp_us;
  }

  for (uint16_t f = 0U; f <= i; f++) {
    if (prv_next(&it, &timestamp_us) == nullptr) {
      return batch->timestamp_us;
    }
  }

  return timestamp_us;
}

int pbl_sensor_decode_raw(const struct pbl_sensor_batch *batch, struct pbl_sensor_chan_spec spec,
                          uint16_t first, uint16_t count, int32_t *out) {
  const struct pbl_sensor_chan *chans[3];
  struct prv_iter it;
  int n = prv_find(batch, spec, chans);
  int ret;

  if (n < 0) {
    return n;
  }

  ret = prv_seek(&it, batch, spec.type, first, count);
  if (ret != 0) {
    return ret;
  }

  for (uint16_t f = 0U; f < count; f++) {
    const uint8_t *frame = prv_frame(&it);

    if (PBL_UNLIKELY(frame == nullptr)) {
      return -EINVAL;
    }

    for (int i = 0; i < n; i++) {
      *out++ = prv_raw(frame + chans[i]->offset, chans[i]->format);
    }
  }

  return n;
}

int pbl_sensor_convert(const struct pbl_sensor_batch *batch, struct pbl_sensor_chan_spec spec,
                       uint32_t scale, uint16_t count, const int32_t *raw, int32_t *out) {
  const struct pbl_sensor_chan *chans[3];
  struct prv_conv conv[3];
  int scale_exp = prv_scale_exp(scale);
  int n = prv_find(batch, spec, chans);
  bool sat = false;

  if (scale_exp < 0) {
    return scale_exp;
  }

  if (n < 0) {
    return n;
  }

  for (int i = 0; i < n; i++) {
    prv_conv_init(&conv[i], chans[i], scale_exp);
  }

  for (uint16_t f = 0U; f < count; f++) {
    for (int i = 0; i < n; i++) {
      *out++ = prv_convert(&conv[i], *raw++, &sat);
    }
  }

  return sat ? -ERANGE : n;
}

void pbl_sensor_get_mount_matrix(const struct pbl_sensor *sensor, int8_t matrix[3][3]) {
  for (uint8_t i = 0U; i < 3U; i++) {
    for (uint8_t j = 0U; j < 3U; j++) {
      matrix[i][j] = (sensor->mount.map[i] == j) ? sensor->mount.dir[i] : 0;
    }
  }
}

void pbl_sensor_mount_apply(const struct pbl_sensor *sensor, uint16_t count, int32_t *xyz) {
  for (uint16_t f = 0U; f < count; f++, xyz += 3) {
    int32_t in[3] = {xyz[0], xyz[1], xyz[2]};

    for (uint8_t i = 0U; i < 3U; i++) {
      xyz[i] = sensor->mount.dir[i] * in[sensor->mount.map[i]];
    }
  }
}

int pbl_sensor_decode(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      struct pbl_sensor_chan_spec spec, uint32_t scale, uint16_t first,
                      uint16_t count, int32_t *out) {
  const struct pbl_sensor_chan *chans[3];
  struct prv_conv conv[3];
  int scale_exp = prv_scale_exp(scale);
  struct pbl_sensor_chan_spec src = spec;
  struct prv_iter it;
  bool sat = false;
  int8_t dir = 1;
  int ret;
  int n;

  if (scale_exp < 0) {
    return scale_exp;
  }

  /* A device axis comes from the sensor axis the mount matrix maps to it. */
  if (prv_is_vector(spec.type) && prv_is_axis(spec.mod)) {
    uint8_t axis = prv_axis(spec.mod);

    src.mod = PBL_SENSOR_MOD_X + sensor->mount.map[axis];
    dir = sensor->mount.dir[axis];
  }

  n = prv_find(batch, src, chans);
  if (n < 0) {
    return n;
  }

  ret = prv_seek(&it, batch, spec.type, first, count);
  if (ret != 0) {
    return ret;
  }

  for (int i = 0; i < n; i++) {
    prv_conv_init(&conv[i], chans[i], scale_exp);
  }

  for (uint16_t f = 0U; f < count; f++) {
    const uint8_t *frame = prv_frame(&it);
    int32_t v[3];

    if (PBL_UNLIKELY(frame == nullptr)) {
      return -EINVAL;
    }

    for (int i = 0; i < n; i++) {
      v[i] = prv_convert(&conv[i], prv_raw(frame + chans[i]->offset, chans[i]->format), &sat);
    }

    if (n == 3) {
      pbl_sensor_mount_apply(sensor, 1U, v);
    } else {
      v[0] *= dir;
    }

    for (int i = 0; i < n; i++) {
      *out++ = v[i];
    }
  }

  return sat ? -ERANGE : n;
}

static int prv_check_read(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec) {
  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (spec.type >= PBL_SENSOR_TYPE_COUNT || !pbl_sensor_has_type(sensor, spec.type)) {
    return -ENOTSUP;
  }

  return 0;
}

static int prv_read_frame(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                          struct pbl_sensor_frame *frame, struct pbl_sensor_batch *batch) {
  int ret;

  ret = sensor->ops->read(sensor, spec.type, frame);
  if (ret != 0) {
    return ret;
  }

  *batch = (struct pbl_sensor_batch){
    .data = frame->data,
    .chans = frame->chans,
    .num_chans = frame->num_chans,
    .num_frames = 1U,
    .timestamp_us = frame->timestamp_us,
  };

  return 0;
}

int pbl_sensor_read(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                    uint32_t scale, int32_t *val, uint64_t *timestamp_us) {
  struct pbl_sensor_frame frame = {0};
  struct pbl_sensor_batch batch;
  int ret;

  ret = prv_check_read(sensor, spec);
  if (ret != 0) {
    return ret;
  }

  if (prv_scale_exp(scale) < 0) {
    return -EINVAL;
  }

  pbl_sensor_lock(sensor);
  ret = prv_read_frame(sensor, spec, &frame, &batch);
  if (ret == 0) {
    ret = pbl_sensor_decode(sensor, &batch, spec, scale, 0U, 1U, val);
    if (ret != -ERANGE) {
      ret = (ret < 0) ? -ENOTSUP : 0;
    }
  }
  pbl_sensor_unlock(sensor);

  if (ret == 0 && timestamp_us != nullptr) {
    *timestamp_us = frame.timestamp_us;
  }

  return ret;
}

int pbl_sensor_read_raw(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        int32_t *val, uint64_t *timestamp_us) {
  struct pbl_sensor_frame frame = {0};
  struct pbl_sensor_batch batch;
  int ret;

  ret = prv_check_read(sensor, spec);
  if (ret != 0) {
    return ret;
  }

  pbl_sensor_lock(sensor);
  ret = prv_read_frame(sensor, spec, &frame, &batch);
  if (ret == 0) {
    ret = (pbl_sensor_decode_raw(&batch, spec, 0U, 1U, val) < 0) ? -ENOTSUP : 0;
  }
  pbl_sensor_unlock(sensor);

  if (ret == 0 && timestamp_us != nullptr) {
    *timestamp_us = frame.timestamp_us;
  }

  return ret;
}

int pbl_sensor_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  int ret;

  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (!pbl_sensor_has_type(sensor, spec.type) || sensor->ops->attr_set == nullptr) {
    return -ENOTSUP;
  }

  if (attr == PBL_SENSOR_ATTR_BATCH_MAX) {
    return -EACCES;
  }

  pbl_sensor_lock(sensor);
  ret = sensor->ops->attr_set(sensor, spec, attr, val);
  pbl_sensor_unlock(sensor);

  return ret;
}

int pbl_sensor_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  int ret;

  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (!pbl_sensor_has_type(sensor, spec.type) || sensor->ops->attr_get == nullptr) {
    return -ENOTSUP;
  }

  pbl_sensor_lock(sensor);
  ret = sensor->ops->attr_get(sensor, spec, attr, val);
  pbl_sensor_unlock(sensor);

  return ret;
}

int pbl_sensor_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  int ret;

  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (!pbl_sensor_has_type(sensor, spec.type) || sensor->ops->attr_get_avail == nullptr) {
    return -ENOTSUP;
  }

  pbl_sensor_lock(sensor);
  ret = sensor->ops->attr_get_avail(sensor, spec, attr, avail);
  pbl_sensor_unlock(sensor);

  return ret;
}

int pbl_sensor_set_listener(const struct pbl_sensor *sensor,
                            const struct pbl_sensor_listener *listener) {
  struct pbl_sensor_state *state = sensor->state;
  int ret = 0;

  pbl_irq_lock();
  if (listener != nullptr && state->listener != nullptr && state->listener != listener) {
    ret = -EBUSY;
  } else {
    state->listener = listener;
  }
  pbl_irq_unlock();

  return ret;
}

int pbl_sensor_flush(const struct pbl_sensor *sensor) {
  int ret;

  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (sensor->ops->flush == nullptr) {
    return -ENOTSUP;
  }

  pbl_sensor_lock(sensor);
  ret = sensor->ops->flush(sensor);
  pbl_sensor_unlock(sensor);

  return ret;
}

int pbl_sensor_event_attr_set(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  int ret;

  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (!pbl_sensor_has_event(sensor, type) || sensor->ops->event_attr_set == nullptr) {
    return -ENOTSUP;
  }

  pbl_sensor_lock(sensor);
  ret = sensor->ops->event_attr_set(sensor, type, attr, val);
  pbl_sensor_unlock(sensor);

  return ret;
}

int pbl_sensor_event_attr_get(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                              enum pbl_sensor_event_attr attr, int32_t *val) {
  int ret;

  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (!pbl_sensor_has_event(sensor, type) || sensor->ops->event_attr_get == nullptr) {
    return -ENOTSUP;
  }

  pbl_sensor_lock(sensor);
  ret = sensor->ops->event_attr_get(sensor, type, attr, val);
  pbl_sensor_unlock(sensor);

  return ret;
}

int pbl_sensor_set_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type,
                         bool on) {
  int ret;

  if (!pbl_device_is_ready(&sensor->dev)) {
    return -ENODEV;
  }

  if (!pbl_sensor_has_event(sensor, type)) {
    return -ENOTSUP;
  }

  pbl_sensor_lock(sensor);
  ret = sensor->ops->set_event(sensor, type, on);
  if (ret == 0) {
    if (on) {
      sensor->state->events |= PBL_BIT(type);
    } else {
      sensor->state->events &= ~PBL_BIT(type);
    }
  }
  pbl_sensor_unlock(sensor);

  return ret;
}

bool pbl_sensor_get_event(const struct pbl_sensor *sensor, enum pbl_sensor_event_type type) {
  return (sensor->state->events & PBL_BIT(type)) != 0U;
}

void pbl_sensor_hold(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch) {
  struct pbl_sensor_buf *buf = prv_buf(sensor, batch->data);

  pbl_irq_lock();
  PBL_ASSERTN(buf->owner == OWNER_LISTENER);
  buf->owner = OWNER_HELD;
  pbl_irq_unlock();
}

void pbl_sensor_release(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch) {
  struct pbl_sensor_buf *buf = prv_buf(sensor, batch->data);

  pbl_irq_lock();
  PBL_ASSERTN(buf->owner == OWNER_HELD);
  prv_free(sensor, buf);
  pbl_irq_unlock();
}

uint8_t *pbl_sensor_buf_alloc(const struct pbl_sensor *sensor, uint16_t *size) {
  struct pbl_sensor_state *state = sensor->state;
  uint8_t *data = nullptr;

  pbl_irq_lock();
  for (uint8_t i = 0U; i < state->num_bufs; i++) {
    if (state->bufs[i].owner == OWNER_FREE) {
      state->bufs[i].owner = OWNER_DRIVER;
      data = state->data + (uint32_t)i * state->buf_size;
      break;
    }
  }
  state->starved = (data == nullptr);
  pbl_irq_unlock();

  if (data != nullptr && size != nullptr) {
    *size = state->buf_size;
  }

  return data;
}

void pbl_sensor_buf_free(const struct pbl_sensor *sensor, const uint8_t *data) {
  struct pbl_sensor_buf *buf = prv_buf(sensor, data);

  pbl_irq_lock();
  PBL_ASSERTN(buf->owner == OWNER_DRIVER);
  buf->owner = OWNER_FREE;
  pbl_irq_unlock();
}

void pbl_sensor_report(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch) {
  struct pbl_sensor_state *state = sensor->state;
  struct pbl_sensor_buf *buf = prv_buf(sensor, batch->data);

  pbl_irq_lock();
  PBL_ASSERTN(buf->owner == OWNER_DRIVER);
  buf->batch = *batch;
  buf->seq = state->seq++;
  buf->owner = OWNER_QUEUED;
  pbl_irq_unlock();

  (void)pbl_work_submit(&pbl_sys_workq_high, &state->work);
}

void pbl_sensor_report_event(const struct pbl_sensor *sensor,
                             const struct pbl_sensor_event *event) {
  struct pbl_sensor_state *state = sensor->state;
  struct pbl_sensor_event *queued;
  uint8_t axis;

  if (!pbl_sensor_get_event(sensor, event->type) || !prv_is_axis(event->mod)) {
    return;
  }

  /* The device axis fed by the sensor axis of the event. */
  for (axis = 0U; axis < 2U && sensor->mount.map[axis] != prv_axis(event->mod); axis++) {
  }

  pbl_irq_lock();
  if (state->evq_num < PBL_SENSOR_EVENT_QUEUE_SIZE) {
    queued = &state->evq[(state->evq_first + state->evq_num) % PBL_SENSOR_EVENT_QUEUE_SIZE];
    *queued = (struct pbl_sensor_event){
      .type = event->type,
      .mod = (enum pbl_sensor_mod)(PBL_SENSOR_MOD_X + axis),
      .direction = (int8_t)(event->direction * sensor->mount.dir[axis]),
      .timestamp_us = event->timestamp_us,
    };
    state->evq_num++;
  }
  pbl_irq_unlock();

  (void)pbl_work_submit(&pbl_sys_workq_high, &state->work);
}

void pbl_sensor_rate_reset(struct pbl_sensor_rate *rate, uint32_t nominal_us) {
  *rate = (struct pbl_sensor_rate){.interval_us = nominal_us, .nominal_us = nominal_us};
}

uint32_t pbl_sensor_rate_update(struct pbl_sensor_rate *rate, uint64_t timestamp_us,
                                uint32_t frames) {
  if (rate->last_us != 0U && frames > 0U && timestamp_us > rate->last_us) {
    const uint64_t measured = (timestamp_us - rate->last_us) / frames;
    const uint32_t margin = rate->nominal_us / 4U;

    /* Parts are within a few percent of their nominal rate: the rest is lost frames. */
    if (measured > rate->nominal_us - margin && measured < rate->nominal_us + margin) {
      rate->interval_us = (uint32_t)(((uint64_t)rate->interval_us * 3U + measured + 2U) / 4U);
    }
  }

  rate->last_us = timestamp_us;

  return rate->interval_us;
}
