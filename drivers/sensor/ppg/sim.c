/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/trig.h>
#include <pbl/util/units.h>

#define NUM_CHANS   4U
#define SAMPLE_SIZE 3U
#define BATCH_MAX   32U
#define BUF_SIZE (NUM_CHANS * sizeof(struct pbl_sensor_chan) + BATCH_MAX * NUM_CHANS * SAMPLE_SIZE)
#define MAX_RATE_MHZ   1000000
#define MAX_CURRENT_UA 200000
#define FULL_SCALE     0x800000
#define FULL_SCALE_UV  900000
#define DEFAULT_UA     20000U
#define DEFAULT_OHM    100000U
#define AMBIENT_PA     50000LL
#define LEAKAGE_PA_UA  1LL
#define PERMILLE       1000
#define RED_IR_PCT     50
#define PERCENT        100
#define OHM_UNIT       5000U
/* Amperes per code: FULL_SCALE_UV / (FULL_SCALE * ohm) * 1e-6, with ohm in OHM_UNIT. */
#define SCALE_NUM 90
#define SCALE_DEN 4194304
#define SCALE_EXP (-6)

enum {
  CHAN_GREEN,
  CHAN_RED,
  CHAN_IR,
  CHAN_AMBIENT,
};

static const struct pbl_sensor_chan s_chans[NUM_CHANS] = {
  [CHAN_GREEN] =
      PBL_SENSOR_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN, 0, PBL_SENSOR_FMT_S24_LE,
                      SCALE_NUM, SCALE_DEN *(DEFAULT_OHM / OHM_UNIT), SCALE_EXP, 0),
  [CHAN_RED] =
      PBL_SENSOR_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_RED, 0, PBL_SENSOR_FMT_S24_LE,
                      SCALE_NUM, SCALE_DEN *(DEFAULT_OHM / OHM_UNIT), SCALE_EXP, 0),
  [CHAN_IR] =
      PBL_SENSOR_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_IR, 0, PBL_SENSOR_FMT_S24_LE,
                      SCALE_NUM, SCALE_DEN *(DEFAULT_OHM / OHM_UNIT), SCALE_EXP, 0),
  [CHAN_AMBIENT] =
      PBL_SENSOR_CHAN(PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S24_LE,
                      SCALE_NUM, SCALE_DEN *(DEFAULT_OHM / OHM_UNIT), SCALE_EXP, 0),
};

/* Light coming back from a wrist per LED current, in pA per uA. */
static const int64_t s_ctr[NUM_CHANS] = {
  [CHAN_GREEN] = 100,
  [CHAN_RED] = 1000,
  [CHAN_IR] = 1000,
};

static const int32_t s_gains_ohm[] = {
  10000,  25000,   50000,   75000,   100000,  250000,  500000,
  750000, 1000000, 1250000, 1500000, 1750000, 2000000,
};

static const int32_t s_currents_ua[] = {0, 1, MAX_CURRENT_UA};

static struct {
  struct pbl_delayed_work timer;
  uint32_t interval_us;
  int32_t latency_us;
  uint16_t batch;
  uint8_t enabled;
  uint32_t led_ua[NUM_CHANS];
  uint32_t gain_ohm[NUM_CHANS];
  uint16_t bpm;
  uint16_t perfusion_permille;
  bool pulse_set;
  uint32_t phase;
  struct pbl_sensor_chan read_chans[NUM_CHANS];
} s_sim;

static int prv_chan(struct pbl_sensor_chan_spec spec) {
  for (uint8_t i = 0U; i < NUM_CHANS; i++) {
    if (s_chans[i].type == spec.type && s_chans[i].mod == spec.mod && s_chans[i].idx == spec.idx) {
      return i;
    }
  }

  return -ENOTSUP;
}

static int32_t prv_value(uint8_t chan, int32_t sine) {
  int64_t pa = AMBIENT_PA;
  int64_t value;

  if (s_sim.perfusion_permille == 0U) {
    pa += (int64_t)s_sim.led_ua[chan] * LEAKAGE_PA_UA;
  } else {
    int64_t modulation = s_sim.perfusion_permille;
    int64_t tissue = (int64_t)s_sim.led_ua[chan] * s_ctr[chan];

    if (chan == CHAN_RED) {
      modulation = (modulation * RED_IR_PCT) / PERCENT;
    }

    pa += tissue -
          (tissue * modulation * (TRIG_MAX_RATIO + sine)) / (2LL * PERMILLE * TRIG_MAX_RATIO);
  }

  value = (pa * s_sim.gain_ohm[chan]) / PBL_USEC_PER_SEC;
  value = (value * FULL_SCALE) / FULL_SCALE_UV;

  return (int32_t)PBL_CLAMP(value, -FULL_SCALE, FULL_SCALE - 1);
}

/* The descriptors of the enabled channels at their gain, and the frame size. */
static uint8_t prv_put_chans(struct pbl_sensor_chan *chans, bool enabled_only) {
  uint8_t n = 0U;

  for (uint8_t i = 0U; i < NUM_CHANS; i++) {
    if (enabled_only && (s_sim.enabled & PBL_BIT(i)) == 0U) {
      continue;
    }

    chans[n] = s_chans[i];
    chans[n].offset = n * SAMPLE_SIZE;
    chans[n].scale_den = SCALE_DEN * (int32_t)(s_sim.gain_ohm[i] / OHM_UNIT);
    n++;
  }

  return n;
}

static bool prv_streaming(void) {
  return s_sim.latency_us >= 0 && s_sim.interval_us > 0U && s_sim.enabled != 0U && s_sim.pulse_set;
}

static void prv_put_frame(uint8_t *frame, bool enabled_only, int32_t sine) {
  for (uint8_t i = 0U; i < NUM_CHANS; i++) {
    if (enabled_only && (s_sim.enabled & PBL_BIT(i)) == 0U) {
      continue;
    }

    pbl_put_le24((uint32_t)prv_value(i, sine), frame);
    frame += SAMPLE_SIZE;
  }
}

static void prv_report(const struct pbl_sensor *sensor, uint64_t now_us) {
  uint32_t step = (TRIG_MAX_ANGLE * (uint32_t)s_sim.bpm) /
                  (uint32_t)((PBL_USEC_PER_SEC * PBL_SEC_PER_MIN) / s_sim.interval_us);
  uint8_t *buf = pbl_sensor_buf_alloc(sensor, nullptr);
  struct pbl_sensor_chan *chans = (struct pbl_sensor_chan *)buf;
  struct pbl_sensor_batch batch;
  uint8_t *frame;
  uint8_t num_chans;

  if (buf == nullptr) {
    return;
  }

  num_chans = prv_put_chans(chans, true);
  frame = buf + num_chans * sizeof(struct pbl_sensor_chan);

  batch = (struct pbl_sensor_batch){
    .data = frame,
    .chans = chans,
    .num_chans = num_chans,
    .stride = num_chans * SAMPLE_SIZE,
    .num_frames = s_sim.batch,
    .timestamp_us = now_us,
    .interval_us = s_sim.interval_us,
  };

  for (uint16_t f = 0U; f < s_sim.batch; f++) {
    prv_put_frame(frame, true, sin_lookup((int32_t)(s_sim.phase % TRIG_MAX_ANGLE)));
    s_sim.phase += step;
    frame += batch.stride;
  }

  pbl_sensor_report(sensor, &batch);
}

static void prv_timer_fn(struct pbl_work *work) {
  const struct pbl_sensor *sensor = SIM_PPG;

  pbl_sensor_lock(sensor);

  if (prv_streaming()) {
    prv_report(sensor, pbl_uptime_us());
    pbl_delayed_work_schedule_next(&s_sim.timer,
                                   pbl_ms_to_ticks((s_sim.interval_us * s_sim.batch) / 1000U));
  }

  pbl_sensor_unlock(sensor);
}

static void prv_update(void) {
  s_sim.batch = pbl_sensor_latency_to_frames(s_sim.latency_us, s_sim.interval_us, BATCH_MAX);

  if (prv_streaming()) {
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_sim.timer,
                                PBL_MSEC((s_sim.interval_us * s_sim.batch) / 1000U));
  } else {
    (void)pbl_delayed_work_cancel(&s_sim.timer);
  }
}

void pbl_ppg_sim_set_pulse(const struct pbl_sensor *sensor, uint16_t bpm,
                           uint16_t perfusion_permille) {
  pbl_sensor_lock(sensor);
  s_sim.bpm = bpm;
  s_sim.perfusion_permille = PBL_MIN(perfusion_permille, PERMILLE);
  if (!s_sim.pulse_set) {
    s_sim.pulse_set = true;
    prv_update();
  }
  pbl_sensor_unlock(sensor);
}

static int prv_init(const struct pbl_sensor *sensor) {
  pbl_delayed_work_init(&s_sim.timer, prv_timer_fn);
  s_sim.latency_us = PBL_SENSOR_LATENCY_NONE;
  s_sim.enabled = PBL_BIT(NUM_CHANS) - 1U;

  for (uint8_t i = 0U; i < NUM_CHANS; i++) {
    s_sim.led_ua[i] = (i == CHAN_AMBIENT) ? 0U : DEFAULT_UA;
    s_sim.gain_ohm[i] = DEFAULT_OHM;
  }

  return 0;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  if (!s_sim.pulse_set) {
    return -ENODATA;
  }

  frame->num_chans = prv_put_chans(s_sim.read_chans, false);
  frame->chans = s_sim.read_chans;
  frame->timestamp_us = pbl_uptime_us();
  prv_put_frame(frame->data, false, sin_lookup((int32_t)(s_sim.phase % TRIG_MAX_ANGLE)));

  return 0;
}

static int prv_attr_set(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  int chan = prv_chan(spec);
  uint8_t gain = 0U;

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      if (*val < 0) {
        return -EINVAL;
      }
      s_sim.interval_us = (*val > 0) ? pbl_sensor_mhz_to_us(PBL_MIN(*val, MAX_RATE_MHZ)) : 0U;
      *val = pbl_sensor_us_to_mhz(s_sim.interval_us);
      break;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      s_sim.latency_us = (*val < 0) ? PBL_SENSOR_LATENCY_NONE : *val;
      break;
    case PBL_SENSOR_ATTR_ENABLE:
      if (chan < 0) {
        return chan;
      }
      s_sim.enabled =
          (*val != 0) ? (s_sim.enabled | PBL_BIT(chan)) : (s_sim.enabled & ~PBL_BIT(chan));
      *val = (*val != 0) ? 1 : 0;
      break;
    case PBL_SENSOR_ATTR_LED_CURRENT:
      if (chan < 0 || chan == CHAN_AMBIENT) {
        return -ENOTSUP;
      }
      s_sim.led_ua[chan] = (uint32_t)PBL_CLAMP(*val, 0, MAX_CURRENT_UA);
      *val = (int32_t)s_sim.led_ua[chan];
      break;
    case PBL_SENSOR_ATTR_TIA_RESISTANCE:
      if (chan < 0) {
        return chan;
      }
      while ((gain + 1U) < PBL_ARRAY_SIZE(s_gains_ohm) && s_gains_ohm[gain + 1U] <= *val) {
        gain++;
      }
      s_sim.gain_ohm[chan] = (uint32_t)s_gains_ohm[gain];
      *val = s_gains_ohm[gain];
      break;
    default:
      return -ENOTSUP;
  }

  prv_update();
  if (attr == PBL_SENSOR_ATTR_REPORT_LATENCY && s_sim.latency_us >= 0 && s_sim.interval_us > 0U) {
    *val = (int32_t)(s_sim.batch * s_sim.interval_us);
  }

  return 0;
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  int chan = prv_chan(spec);

  switch (attr) {
    case PBL_SENSOR_ATTR_SAMPLING_FREQUENCY:
      *val = pbl_sensor_us_to_mhz(s_sim.interval_us);
      return 0;
    case PBL_SENSOR_ATTR_REPORT_LATENCY:
      *val = s_sim.latency_us;
      return 0;
    case PBL_SENSOR_ATTR_BATCH_MAX:
      *val = (int32_t)BATCH_MAX;
      return 0;
    case PBL_SENSOR_ATTR_ENABLE:
      if (chan < 0) {
        return chan;
      }
      *val = (s_sim.enabled & PBL_BIT(chan)) != 0U;
      return 0;
    case PBL_SENSOR_ATTR_LED_CURRENT:
      if (chan < 0 || chan == CHAN_AMBIENT) {
        return -ENOTSUP;
      }
      *val = (int32_t)s_sim.led_ua[chan];
      return 0;
    case PBL_SENSOR_ATTR_TIA_RESISTANCE:
      if (chan < 0) {
        return chan;
      }
      *val = (int32_t)s_sim.gain_ohm[chan];
      return 0;
    default:
      return -ENOTSUP;
  }
}

static int prv_attr_get_avail(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                              enum pbl_sensor_attr attr, struct pbl_sensor_attr_avail *avail) {
  switch (attr) {
    case PBL_SENSOR_ATTR_LED_CURRENT:
      *avail = (struct pbl_sensor_attr_avail){
        .kind = PBL_SENSOR_AVAIL_RANGE,
        .num = PBL_ARRAY_SIZE(s_currents_ua),
        .vals = s_currents_ua,
      };
      return 0;
    case PBL_SENSOR_ATTR_TIA_RESISTANCE:
      *avail = (struct pbl_sensor_attr_avail){
        .kind = PBL_SENSOR_AVAIL_LIST,
        .num = PBL_ARRAY_SIZE(s_gains_ohm),
        .vals = s_gains_ohm,
      };
      return 0;
    default:
      return -ENOTSUP;
  }
}

static const struct pbl_sensor_ops s_ops = {
  .init = prv_init,
  .read = prv_read,
  .attr_set = prv_attr_set,
  .attr_get = prv_attr_get,
  .attr_get_avail = prv_attr_get_avail,
};

PBL_SENSOR_STREAM_STATE_DEFINE(pbl_ppg_sim, 2, BUF_SIZE);
const struct pbl_sensor pbl_ppg_sim =
    PBL_SENSOR_INIT(pbl_ppg_sim, "ppg", nullptr, &s_ops, s_chans, 0U, PBL_SENSOR_MOUNT_IDENTITY);
PBL_DEVICE_REGISTER(pbl_ppg_sim, &pbl_ppg_sim.dev);
