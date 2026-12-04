/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "hrm_agc.h"

#include <errno.h>
#include <inttypes.h>
#include <string.h>

#include <pbl/drivers/sensor.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <pebble/services/hrm/hrm_manager.h>
#include <pebble/services/hrm/hrm_ppg.h>

PBL_LOG_MODULE_DECLARE(service_hrm, CONFIG_SERVICE_HRM_LOG_LEVEL);

#define HR_RATE_HZ           25U
#define HRV_RATE_HZ          100U
#define ACCEL_RATE_HZ        (HRM_MANAGER_ACCEL_RATE_MILLIHZ / 1000U)
#define BATCH_MS_DEFAULT     3200U
#define BATCH_MS_LOW_LATENCY 1000U
#define RING_FRAMES          256U
#define PROCESS_CHUNK        8U
#define MILLI                1000U
#define PICO_EXP             12

/* Physiological bounds of a wrist heart rate reading. */
#define HR_MIN_PLAUSIBLE_BPM 25U
#define HR_MAX_PLAUSIBLE_BPM 240U

/* Front end channels of each role, and their AGC limits. */
static const struct hrm_ppg_slot_config s_role_defaults[HRM_PPG_NUM_ROLES] = {
  [HRM_PPG_ROLE_GREEN] =
      {
        .role = HRM_PPG_ROLE_GREEN,
        .type = PBL_SENSOR_INTENSITY,
        .mod = PBL_SENSOR_MOD_LIGHT_GREEN,
        .agc = true,
        .agc_target = HRM_PPG_AGC_GENERAL,
        .initial_ua = 19608U,
        .initial_gain_ohm = 250000U,
        .min_ua = 9412U,
        .max_ua = 149804U,
        .max_gain_ohm = 1000000U,
      },
  [HRM_PPG_ROLE_RED] =
      {
        .role = HRM_PPG_ROLE_RED,
        .type = PBL_SENSOR_INTENSITY,
        .mod = PBL_SENSOR_MOD_LIGHT_RED,
        .agc = true,
        .agc_target = HRM_PPG_AGC_SPO2,
        .initial_ua = 19608U,
        .initial_gain_ohm = 25000U,
        .min_ua = 19608U,
        .max_ua = 99608U,
        .max_gain_ohm = 1000000U,
      },
  [HRM_PPG_ROLE_IR] =
      {
        .role = HRM_PPG_ROLE_IR,
        .type = PBL_SENSOR_INTENSITY,
        .mod = PBL_SENSOR_MOD_LIGHT_IR,
        .agc = true,
        .agc_target = HRM_PPG_AGC_SPO2,
        .initial_ua = 19608U,
        .initial_gain_ohm = 25000U,
        .min_ua = 19608U,
        .max_ua = 99608U,
        .max_gain_ohm = 1000000U,
      },
  [HRM_PPG_ROLE_WEAR] =
      {
        .role = HRM_PPG_ROLE_WEAR,
        .type = PBL_SENSOR_PROXIMITY,
        .mod = PBL_SENSOR_MOD_NONE,
      },
  [HRM_PPG_ROLE_AMBIENT] = {
    .role = HRM_PPG_ROLE_AMBIENT,
    .type = PBL_SENSOR_INTENSITY,
    .mod = PBL_SENSOR_MOD_NONE,
  },
};

struct hrm_ppg_ring_frame {
  int32_t value[HRM_PPG_MAX_CHANNELS];
  uint32_t time_ms;
};

static struct {
  struct pbl_mutex lock;
  bool running;
  uint32_t generation;
  bool process_pending;
  bool process_resumed;
  struct hrm_ppg_session session;
  struct hrm_ppg_slot_config roles[HRM_PPG_NUM_ROLES];
  struct hrm_agc_slot agc[HRM_PPG_NUM_ROLES];
  struct pbl_sensor_chan chans[HRM_PPG_MAX_CHANNELS];
  struct hrm_ppg_ring_frame *ring;
  uint16_t ring_head;
  uint16_t ring_count;
  uint32_t ring_dropped;
  struct hrm_ppg_frame frame;
  AccelRawData accel[HRM_MANAGER_MAX_ACCEL_SAMPLES];
  uint32_t accel_count;
  uint32_t accel_next;
  uint32_t accel_phase;
  bool is_wear;
  bool spo2_assumed_wear;
  bool wear_before_spo2;
} s_ppg = {
  .lock = PBL_MUTEX_INITIALIZER,
  /* Unknown until the first wear verdict, which can take minutes while moving. */
  .is_wear = true,
};

static struct pbl_sensor_chan_spec prv_spec(const struct hrm_ppg_channel *channel) {
  return hrm_agc_spec(&s_ppg.roles[channel->role], channel->rx);
}

int64_t hrm_ppg_value_to_pa(enum hrm_ppg_role role, uint8_t rx, int32_t value) {
  struct pbl_sensor_chan chan = {};
  int64_t v;
  int exp;

  pbl_mutex_lock(&s_ppg.lock, PBL_FOREVER);
  for (uint8_t i = 0U; i < s_ppg.session.num_channels; i++) {
    if (s_ppg.session.channels[i].role == role && s_ppg.session.channels[i].rx == rx) {
      chan = s_ppg.chans[i];
    }
  }
  pbl_mutex_unlock(&s_ppg.lock);

  if (chan.scale_den == 0) {
    return 0;
  }

  v = (int64_t)value * chan.scale_num;
  for (exp = chan.scale_exp + PICO_EXP; exp > 0; exp--) {
    v *= 10;
  }
  for (; exp < 0; exp++) {
    v /= 10;
  }

  return v / chan.scale_den;
}

void hrm_ppg_report_bpm(uint8_t bpm, uint8_t confidence) {
  HRMData data = {.features = HRMFeature_BPM};

  PBL_LOG_DBG("BPM %" PRIu8 " (confidence %" PRIu8 ", wear %u)", bpm, confidence, s_ppg.is_wear);

  if (!s_ppg.is_wear) {
    data.off_wrist = true;
  } else if ((bpm < HR_MIN_PLAUSIBLE_BPM) || (bpm > HR_MAX_PLAUSIBLE_BPM)) {
    PBL_LOG_WRN("Dropping implausible BPM %" PRIu8, bpm);
  } else {
    data.hrm_bpm = bpm;
    data.hrm_confidence = PBL_MIN(confidence, 100U);
  }

  hrm_manager_new_data_cb(&data);
}

void hrm_ppg_report_spo2(uint8_t percent, uint8_t confidence, uint8_t valid_level, bool invalid) {
  HRMData data = {
    .features = HRMFeature_SpO2,
    .spo2_percent = percent,
    .off_wrist = !s_ppg.is_wear,
    .spo2_confidence = PBL_MIN(confidence, 100U),
    .spo2_valid_level = valid_level,
    .spo2_invalid = invalid,
  };

  PBL_LOG_DBG("SpO2 %" PRIu8 " (confidence %" PRIu8 ", valid %" PRIu8 ", invalid %u, wear %u)",
              percent, confidence, valid_level, invalid, s_ppg.is_wear);

  hrm_manager_new_data_cb(&data);
}

void hrm_ppg_report_hrv(const int32_t *rri_ms, uint8_t num, uint8_t confidence) {
  PBL_LOG_DBG("HRV n=%u (confidence %" PRIu8 ", wear %u)", num, confidence, s_ppg.is_wear);

  if (!s_ppg.is_wear) {
    const HRMData data = {.features = HRMFeature_HRV, .off_wrist = true};

    hrm_manager_new_data_cb(&data);
    return;
  }

  for (uint8_t i = 0U; i < num; i++) {
    HRMData data = {.features = HRMFeature_HRV};

    if ((rri_ms[i] <= 0) || (rri_ms[i] > UINT16_MAX)) {
      continue;
    }

    data.hrv_ppi_ms = (uint16_t)rri_ms[i];
    data.hrv_confidence = PBL_MIN(confidence, 100U);
    hrm_manager_new_data_cb(&data);
  }
}

void hrm_ppg_report_wear(bool worn) {
  PBL_LOG_DBG("Wear %u", worn);

  s_ppg.is_wear = worn;
}

static void prv_set_wear_policy(bool spo2_path) {
  if (spo2_path) {
    if (!s_ppg.spo2_assumed_wear) {
      s_ppg.wear_before_spo2 = s_ppg.is_wear;
      s_ppg.spo2_assumed_wear = true;
    }

    s_ppg.is_wear = true;
  } else if (s_ppg.spo2_assumed_wear) {
    s_ppg.is_wear = s_ppg.wear_before_spo2;
    s_ppg.spo2_assumed_wear = false;
  }
}

static void prv_take_accel(void) {
  HRMAccelData *accel = hrm_manager_get_accel_data();
  uint32_t n = PBL_MIN(accel->num_samples, PBL_ARRAY_SIZE(s_ppg.accel));

  if (n > 0U) {
    memcpy(s_ppg.accel, accel->data, n * sizeof(s_ppg.accel[0]));
    s_ppg.accel_count = n;
    s_ppg.accel_next = 0U;
  }

  hrm_manager_release_accel_data();
}

static void prv_frame_accel(struct hrm_ppg_frame *frame) {
  const AccelRawData *sample;

  if (s_ppg.accel_count == 0U) {
    return;
  }

  sample = &s_ppg.accel[s_ppg.accel_next];
  frame->accel_mg[0] = sample->x;
  frame->accel_mg[1] = sample->y;
  frame->accel_mg[2] = sample->z;

  s_ppg.accel_phase += ACCEL_RATE_HZ;
  while ((s_ppg.accel_phase >= s_ppg.session.sample_rate_hz) &&
         ((s_ppg.accel_next + 1U) < s_ppg.accel_count)) {
    s_ppg.accel_phase -= s_ppg.session.sample_rate_hz;
    s_ppg.accel_next++;
  }

  s_ppg.accel_phase = PBL_MIN(s_ppg.accel_phase, s_ppg.session.sample_rate_hz);
}

static void prv_handle_frame(const struct hrm_ppg_ring_frame *ring_frame) {
  const struct hrm_ppg_session *session = &s_ppg.session;

  for (uint8_t i = 0U; i < session->num_channels; i++) {
    const struct hrm_ppg_channel *channel = &session->channels[i];
    struct hrm_agc_slot *agc = &s_ppg.agc[channel->role];

    s_ppg.frame.value[i] = ring_frame->value[i];
    s_ppg.frame.led_ua[i] = agc->led_ua;
    s_ppg.frame.gain_ohm[i] = (uint32_t)agc->gains_ohm[agc->gain_idx[channel->rx]];

    if (s_ppg.roles[channel->role].agc) {
      hrm_agc_sample(agc, channel->rx, ring_frame->value[i], ring_frame->time_ms);
    }
  }

  prv_frame_accel(&s_ppg.frame);
  HRM_PPG_BACKEND.process(&s_ppg.frame);
}

static uint16_t prv_pop(struct hrm_ppg_ring_frame *out, uint32_t generation) {
  uint16_t n = 0U;

  pbl_mutex_lock(&s_ppg.lock, PBL_FOREVER);

  if (s_ppg.running && (s_ppg.generation == generation)) {
    while ((n < PROCESS_CHUNK) && (s_ppg.ring_count > 0U)) {
      uint16_t tail = (s_ppg.ring_head + RING_FRAMES - s_ppg.ring_count) % RING_FRAMES;

      out[n++] = s_ppg.ring[tail];
      s_ppg.ring_count--;
    }
  }

  if (n == 0U) {
    s_ppg.process_pending = false;
    s_ppg.process_resumed = false;
  }

  pbl_mutex_unlock(&s_ppg.lock);

  return n;
}

static void prv_process(void *data);

/* Lets other system work run before the next chunk. */
static void prv_requeue(void *data) {
  pbl_mutex_lock(&s_ppg.lock, PBL_FOREVER);

  s_ppg.process_resumed = pbl_sys_work_call(prv_process, data);
  if (!s_ppg.process_resumed) {
    s_ppg.process_pending = false;
  }

  pbl_mutex_unlock(&s_ppg.lock);
}

static void prv_process(void *data) {
  uint32_t generation = (uint32_t)(uintptr_t)data;
  struct hrm_ppg_ring_frame frames[PROCESS_CHUNK];
  uint16_t n;

  // A resumed run keeps the accelerometer samples its first chunk took
  if (!s_ppg.process_resumed) {
    prv_take_accel();
  }

  n = prv_pop(frames, generation);

  for (uint16_t i = 0U; i < n; i++) {
    prv_handle_frame(&frames[i]);
  }

  if (n > 0U) {
    prv_requeue(data);
  }
}

/* Decodes the session channels of a batch into the ring. */
static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  const struct hrm_ppg_session *session = &s_ppg.session;
  uint16_t frames = pbl_sensor_num_frames(batch, PBL_SENSOR_INTENSITY);

  pbl_mutex_lock(&s_ppg.lock, PBL_FOREVER);

  if (!s_ppg.running) {
    pbl_mutex_unlock(&s_ppg.lock);
    return;
  }

  for (uint8_t c = 0U; c < session->num_channels; c++) {
    struct pbl_sensor_chan_spec spec = prv_spec(&session->channels[c]);

    for (uint8_t i = 0U; i < batch->num_chans; i++) {
      if (batch->chans[i].type == spec.type && batch->chans[i].mod == spec.mod &&
          batch->chans[i].idx == spec.idx) {
        s_ppg.chans[c] = batch->chans[i];
      }
    }
  }

  for (uint16_t f = 0U; f < frames; f++) {
    struct hrm_ppg_ring_frame *frame = &s_ppg.ring[s_ppg.ring_head];

    if (s_ppg.ring_count == RING_FRAMES) {
      s_ppg.ring_dropped++;
      continue;
    }

    for (uint8_t c = 0U; c < session->num_channels; c++) {
      if (pbl_sensor_decode_raw(batch, prv_spec(&session->channels[c]), f, 1U, &frame->value[c]) !=
          1) {
        frame->value[c] = 0;
      }
    }

    frame->time_ms = (uint32_t)(pbl_sensor_frame_time(batch, PBL_SENSOR_INTENSITY, f) / MILLI);
    s_ppg.ring_head = (s_ppg.ring_head + 1U) % RING_FRAMES;
    s_ppg.ring_count++;
  }

  if (s_ppg.ring_dropped > 0U) {
    PBL_LOG_WRN("Dropped %" PRIu32 " frames", s_ppg.ring_dropped);
    s_ppg.ring_dropped = 0U;
  }

  if (!s_ppg.process_pending) {
    s_ppg.process_pending = pbl_sys_work_call(prv_process, (void *)(uintptr_t)s_ppg.generation);
  }

  pbl_mutex_unlock(&s_ppg.lock);
}

static const struct pbl_sensor_listener s_listener = {.batch = prv_batch};

static uint32_t prv_roles(HRMFeature features) {
  uint32_t roles = 0U;
  bool spo2 = (features & HRMFeature_SpO2) != 0U;
  bool green = (features & (HRMFeature_BPM | HRMFeature_HRV)) != 0U;

#ifndef CONFIG_MFG
  if (spo2) {
    green = false;
  }
#endif

  if (spo2) {
    roles |= (1U << HRM_PPG_ROLE_RED) | (1U << HRM_PPG_ROLE_IR);
  }

  if (green || !spo2) {
    roles |= (1U << HRM_PPG_ROLE_GREEN) | (1U << HRM_PPG_ROLE_WEAR) | (1U << HRM_PPG_ROLE_AMBIENT);
  }

  return roles;
}

/* The photodiodes the front end has for each role: all of them for green, the first otherwise. */
static void prv_map_roles(void) {
  const struct pbl_sensor_chan *chans;
  uint8_t num;

  chans = pbl_sensor_get_chans(PPG, &num);

  for (uint8_t role = 0U; role < HRM_PPG_NUM_ROLES; role++) {
    struct hrm_ppg_slot_config *config = &s_ppg.roles[role];

    *config = s_role_defaults[role];

    for (uint8_t i = 0U; i < num; i++) {
      if (chans[i].type == config->type && chans[i].mod == config->mod &&
          chans[i].idx < HRM_AGC_MAX_RX) {
        config->rx_mask |= (uint8_t)(1U << chans[i].idx);
      }
    }

    if (role != HRM_PPG_ROLE_GREEN && config->rx_mask != 0U) {
      config->rx_mask = (uint8_t)(1U << PBL_CTZ(config->rx_mask));
    }
  }
}

static void prv_build_session(HRMFeature features) {
  struct hrm_ppg_session *session = &s_ppg.session;
  uint32_t roles = prv_roles(features);

  session->num_channels = 0U;

  for (uint8_t role = 0U; role < HRM_PPG_NUM_ROLES; role++) {
    const struct hrm_ppg_slot_config *config = &s_ppg.roles[role];

    if ((roles & (1U << role)) == 0U) {
      continue;
    }

    for (uint8_t rx = 0U; rx < HRM_AGC_MAX_RX; rx++) {
      if ((config->rx_mask & (1U << rx)) == 0U || session->num_channels == HRM_PPG_MAX_CHANNELS) {
        continue;
      }

      session->channels[session->num_channels++] = (struct hrm_ppg_channel){
        .role = (enum hrm_ppg_role)role,
        .rx = rx,
      };
    }
  }
}

/* Enables the session channels alone. */
static int prv_enable_channels(void) {
  const struct pbl_sensor_chan *chans;
  uint8_t num;
  int ret;

  chans = pbl_sensor_get_chans(PPG, &num);

  for (uint8_t i = 0U; i < num; i++) {
    struct pbl_sensor_chan_spec spec = PBL_SENSOR_SPEC(chans[i].type, chans[i].mod, chans[i].idx);
    int32_t on = 0;

    for (uint8_t c = 0U; c < s_ppg.session.num_channels; c++) {
      struct pbl_sensor_chan_spec used = prv_spec(&s_ppg.session.channels[c]);

      on |= used.type == spec.type && used.mod == spec.mod && used.idx == spec.idx;
    }

    ret = pbl_sensor_attr_set(PPG, spec, PBL_SENSOR_ATTR_ENABLE, &on);
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

/* Reads the settings of channels without AGC. */
static int prv_read_settings(struct hrm_agc_slot *agc, const struct hrm_ppg_slot_config *config) {
  struct pbl_sensor_chan_spec spec = hrm_agc_spec(config, (uint8_t)PBL_CTZ(config->rx_mask));
  struct pbl_sensor_attr_avail gains;
  int32_t val;
  int ret;

  ret = pbl_sensor_attr_get_avail(PPG, spec, PBL_SENSOR_ATTR_TIA_RESISTANCE, &gains);
  if (ret != 0) {
    return ret;
  }

  *agc = (struct hrm_agc_slot){
    .config = config,
    .gains_ohm = gains.vals,
    .num_gains = gains.num,
  };

  for (uint8_t rx = 0U; rx < HRM_AGC_MAX_RX; rx++) {
    if ((config->rx_mask & (1U << rx)) == 0U) {
      continue;
    }

    ret = pbl_sensor_attr_get(PPG, hrm_agc_spec(config, rx), PBL_SENSOR_ATTR_TIA_RESISTANCE, &val);
    if (ret != 0) {
      return ret;
    }

    while (((agc->gain_idx[rx] + 1U) < gains.num) && (gains.vals[agc->gain_idx[rx]] < val)) {
      agc->gain_idx[rx]++;
    }
  }

  ret = pbl_sensor_attr_get(PPG, spec, PBL_SENSOR_ATTR_LED_CURRENT, &val);
  agc->led_ua = (ret == 0) ? (uint32_t)val : 0U;

  return 0;
}

static int prv_start_channels(void) {
  int ret;

  for (uint8_t role = 0U; role < HRM_PPG_NUM_ROLES; role++) {
    const struct hrm_ppg_slot_config *config = &s_ppg.roles[role];
    bool used = false;

    for (uint8_t i = 0U; i < s_ppg.session.num_channels; i++) {
      used |= (s_ppg.session.channels[i].role == role);
    }

    if (!used) {
      continue;
    }

    if (config->agc) {
      ret = hrm_agc_init(&s_ppg.agc[role], config, s_ppg.session.sample_rate_hz);
    } else {
      ret = prv_read_settings(&s_ppg.agc[role], config);
    }

    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

static int prv_set_streaming(uint32_t rate_hz, int32_t latency_us) {
  int32_t mhz = (int32_t)(rate_hz * MILLI);
  int ret;

  ret = pbl_sensor_attr_set(PPG, PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY),
                            PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &mhz);
  if (ret != 0) {
    return ret;
  }

  return pbl_sensor_attr_set(PPG, PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY),
                             PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us);
}

static int prv_start_locked(HRMFeature features, bool low_latency) {
  struct hrm_ppg_session *session = &s_ppg.session;
  uint32_t batch_ms = low_latency ? BATCH_MS_LOW_LATENCY : BATCH_MS_DEFAULT;
  struct pbl_sensor_attr_avail led;
  int ret;

  if (!pbl_sensor_is_ready(PPG)) {
    return -ENODEV;
  }

  prv_map_roles();

  session->features = features;
#ifdef CONFIG_HRM_HRV
  session->sample_rate_hz = (features & HRMFeature_HRV) ? HRV_RATE_HZ : HR_RATE_HZ;
#else
  session->sample_rate_hz = HR_RATE_HZ;
#endif

  prv_build_session(features);
  if (session->num_channels == 0U) {
    return -EINVAL;
  }

  ret = pbl_sensor_attr_get_avail(PPG, hrm_agc_spec(&s_ppg.roles[session->channels[0].role], 0U),
                                  PBL_SENSOR_ATTR_LED_CURRENT, &led);
  session->max_led_ua = (ret == 0 && led.num > 0U) ? (uint32_t)led.vals[led.num - 1U] : 0U;

  ret = prv_enable_channels();
  if (ret != 0) {
    return ret;
  }

  ret = prv_start_channels();
  if (ret != 0) {
    return ret;
  }

  ret = HRM_PPG_BACKEND.start(session);
  if (ret != 0) {
    return ret;
  }

  memset(s_ppg.chans, 0, sizeof(s_ppg.chans));
  s_ppg.ring_head = 0U;
  s_ppg.ring_count = 0U;
  s_ppg.accel_count = 0U;
  s_ppg.accel_phase = 0U;
  s_ppg.generation++;
  s_ppg.process_pending = false;
  s_ppg.process_resumed = false;
  s_ppg.running = true;

  ret = prv_set_streaming(session->sample_rate_hz, (int32_t)(batch_ms * MILLI));
  if (ret != 0) {
    s_ppg.running = false;
    (void)prv_set_streaming(0U, PBL_SENSOR_LATENCY_NONE);
    HRM_PPG_BACKEND.stop();
    return ret;
  }

  return 0;
}

static void prv_free_ring(void) {
  pbl_free(s_ppg.ring);
  s_ppg.ring = nullptr;
}

int hrm_ppg_start(HRMFeature features, bool low_latency) {
  int ret;

  if (s_ppg.running) {
    hrm_ppg_stop();
  }

  s_ppg.ring = pbl_malloc(RING_FRAMES * sizeof(*s_ppg.ring));
  if (s_ppg.ring == nullptr) {
    return -ENOMEM;
  }

  prv_set_wear_policy((prv_roles(features) & (1U << HRM_PPG_ROLE_GREEN)) == 0U);

  ret = pbl_sensor_set_listener(PPG, &s_listener);
  if (ret == 0) {
    pbl_mutex_lock(&s_ppg.lock, PBL_FOREVER);
    ret = prv_start_locked(features, low_latency);
    pbl_mutex_unlock(&s_ppg.lock);
  }

  if (ret != 0) {
    (void)pbl_sensor_set_listener(PPG, nullptr);
    prv_free_ring();
    PBL_LOG_ERR("Could not start the front end (%d)", ret);
  }

  return ret;
}

void hrm_ppg_stop(void) {
  int ret;

  if (!s_ppg.running) {
    return;
  }

  pbl_mutex_lock(&s_ppg.lock, PBL_FOREVER);
  s_ppg.running = false;
  pbl_mutex_unlock(&s_ppg.lock);

  ret = prv_set_streaming(0U, PBL_SENSOR_LATENCY_NONE);
  (void)pbl_sensor_set_listener(PPG, nullptr);

  pbl_mutex_lock(&s_ppg.lock, PBL_FOREVER);
  prv_free_ring();
  s_ppg.ring_count = 0U;
  pbl_mutex_unlock(&s_ppg.lock);

  if (ret != 0) {
    PBL_LOG_ERR("Could not stop the front end (%d)", ret);
  }

  HRM_PPG_BACKEND.stop();
}

bool hrm_ppg_is_running(void) {
  return s_ppg.running;
}

void hrm_ppg_set_scene(HRMActivityScene scene) {
  if (HRM_PPG_BACKEND.set_scene != nullptr) {
    HRM_PPG_BACKEND.set_scene(scene);
  }
}
