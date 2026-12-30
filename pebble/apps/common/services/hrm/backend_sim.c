/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/drivers/sensor.h>
#include <pbl/drivers/sensor/sim.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pebble/services/hrm/hrm_ppg.h>
#include <pebble/services/hrm/hrm_sim.h>

#define SEC_PER_MIN    60
#define FRAC_SHIFT     8
#define BASELINE_SHIFT 5
/* Frames the baseline takes to settle after a restart, before beats are timed. */
#define SETTLE_FRAMES           (3U << BASELINE_SHIFT)
#define BEATS                   4U
#define PERIOD_TOLERANCE_PCT    3
#define PERCENT                 100
#define PERFUSION_STEP_PERMILLE 5U
#define WEAR_MIN_PA             500000LL
/* A level change above 1/5 is a gain step, not a pulse. */
#define STEP_DIV 5

/* Confidence for each injected grade. */
static const uint8_t s_confidence[] = {20U, 50U, 70U, 85U, 95U};

static struct {
  const struct hrm_ppg_session *session;
  int8_t green;
  uint32_t frame;
  bool baseline_valid;
  int64_t baseline;
  uint32_t settle;
  int32_t prev_ac;
  bool beat_open;
  int64_t beat_start;
  int64_t beat_sum;
  uint32_t beat_count;
  int32_t beat_max;
  int32_t beat_min;
  int64_t periods[BEATS];
  uint32_t num_periods;
  int64_t dc;
  int32_t amplitude;
} s_sim;

static int prv_start(const struct hrm_ppg_session *session) {
  memset(&s_sim, 0, sizeof(s_sim));
  s_sim.session = session;
  s_sim.green = -1;

  for (uint8_t i = 0U; i < session->num_channels; i++) {
    if (session->channels[i].role == HRM_PPG_ROLE_GREEN) {
      s_sim.green = (int8_t)i;
      break;
    }
  }

  return 0;
}

static void prv_stop(void) {
  s_sim.session = nullptr;
}

static void prv_end_beat(int64_t crossing) {
  if (s_sim.beat_open && (s_sim.beat_count > 0U)) {
    memmove(&s_sim.periods[1], &s_sim.periods[0], (BEATS - 1U) * sizeof(s_sim.periods[0]));
    s_sim.periods[0] = crossing - s_sim.beat_start;
    s_sim.num_periods = PBL_MIN(s_sim.num_periods + 1U, BEATS);
    s_sim.dc = s_sim.beat_sum / s_sim.beat_count;
    s_sim.amplitude = (s_sim.beat_max - s_sim.beat_min) / 2;
  }

  s_sim.beat_open = true;
  s_sim.beat_start = crossing;
  s_sim.beat_sum = 0;
  s_sim.beat_count = 0U;
  s_sim.beat_max = INT32_MIN;
  s_sim.beat_min = INT32_MAX;
}

static bool prv_periods_stable(int64_t *mean) {
  int64_t sum = 0;

  if (s_sim.num_periods < BEATS) {
    return false;
  }

  for (uint32_t i = 0U; i < BEATS; i++) {
    sum += s_sim.periods[i];
  }

  *mean = sum / BEATS;

  for (uint32_t i = 0U; i < BEATS; i++) {
    if ((PERCENT * PBL_ABS(s_sim.periods[i] - *mean)) > (PERIOD_TOLERANCE_PCT * *mean)) {
      return false;
    }
  }

  return *mean > 0;
}

static void prv_report(void) {
  const struct hrm_ppg_session *session = s_sim.session;
  int64_t level = s_sim.baseline_valid ? (s_sim.baseline >> BASELINE_SHIFT) : 0;
  int64_t period;
  uint32_t perfusion;
  uint32_t step;

  if (hrm_ppg_value_to_pa(HRM_PPG_ROLE_GREEN, session->channels[s_sim.green].rx, (int32_t)level) <
      WEAR_MIN_PA) {
    hrm_ppg_report_wear(false);
    hrm_ppg_report_bpm(0U, 0U);
    return;
  }

  if (!prv_periods_stable(&period) || (s_sim.dc <= 0)) {
    return;
  }

  hrm_ppg_report_wear(true);

  perfusion = (uint32_t)(((int64_t)s_sim.amplitude * 2 * 1000) / s_sim.dc);
  step = (perfusion + PERFUSION_STEP_PERMILLE / 2U) / PERFUSION_STEP_PERMILLE;
  step = PBL_CLAMP(step, 1U, PBL_ARRAY_SIZE(s_confidence));

  hrm_ppg_report_bpm(
      (uint8_t)((((int64_t)SEC_PER_MIN * session->sample_rate_hz << FRAC_SHIFT) + period / 2) /
                period),
      s_confidence[step - 1U]);
}

static void prv_process(const struct hrm_ppg_frame *frame) {
  int32_t value;
  int32_t ac;

  if ((s_sim.session == nullptr) || (s_sim.green < 0)) {
    return;
  }

  value = frame->value[s_sim.green];

  if (s_sim.baseline_valid) {
    int64_t level = s_sim.baseline >> BASELINE_SHIFT;

    if ((STEP_DIV * PBL_ABS(value - level)) > PBL_ABS(level)) {
      s_sim.baseline_valid = false;
      s_sim.beat_open = false;
      s_sim.num_periods = 0U;
      s_sim.prev_ac = 0;
    }
  }

  if (!s_sim.baseline_valid) {
    s_sim.baseline = (int64_t)value << BASELINE_SHIFT;
    s_sim.baseline_valid = true;
    s_sim.settle = SETTLE_FRAMES;
  }

  s_sim.baseline += value - (s_sim.baseline >> BASELINE_SHIFT);
  ac = value - (int32_t)(s_sim.baseline >> BASELINE_SHIFT);

  if (s_sim.settle > 0U) {
    s_sim.settle--;
  } else if ((s_sim.prev_ac < 0) && (ac >= 0)) {
    int64_t frac = ((int64_t)(-s_sim.prev_ac) << FRAC_SHIFT) / (ac - s_sim.prev_ac);

    prv_end_beat(((int64_t)(s_sim.frame - 1U) << FRAC_SHIFT) + frac);
  }

  s_sim.prev_ac = ac;
  s_sim.beat_sum += value;
  s_sim.beat_count++;
  s_sim.beat_max = PBL_MAX(s_sim.beat_max, value);
  s_sim.beat_min = PBL_MIN(s_sim.beat_min, value);

  if ((++s_sim.frame % s_sim.session->sample_rate_hz) == 0U) {
    prv_report();
  }
}

const struct hrm_ppg_backend HRM_PPG_BACKEND = {
  .start = prv_start,
  .stop = prv_stop,
  .process = prv_process,
};

void hrm_sim_set_heart_rate(uint8_t bpm, int8_t grade) {
  uint16_t perfusion = 0U;

  if (grade >= 0) {
    perfusion = (uint16_t)((PBL_MIN((size_t)grade, PBL_ARRAY_SIZE(s_confidence) - 1U) + 1U) *
                           PERFUSION_STEP_PERMILLE);
  }

  pbl_ppg_sim_set_pulse(PPG, bpm, perfusion);
}
