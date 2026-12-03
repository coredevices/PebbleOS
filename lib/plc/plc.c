/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/plc/plc.h>

// The periods are compared over this long
#define WINDOW_MS 10U
// A join is smoothed over this long
#define JOIN_US 2500U
// A loss is concealed at full level for this long, then turned down to silence by this long
#define HOLD_MS 10U
#define FADE_MS 60U
// Below this energy per sample there is nothing to find the pitch of
#define ENERGY_FLOOR 100.0f

int pbl_plc_init(struct pbl_plc *plc, const struct pbl_plc_config *config) {
  const uint32_t rate = config->rate;

  if (rate < PBL_PLC_RATE_MIN || rate > PBL_PLC_RATE_MAX || config->rise > PBL_PLC_RISE_MAX) {
    return -EINVAL;
  }

  memset(plc, 0, sizeof(*plc));
  plc->rise = config->rise;
  plc->history_len = PBL_PLC_HISTORY_MS * rate / 1000U;
  plc->pitch_min = PBL_PLC_PITCH_MIN_US * (rate / 1000U) / 1000U;
  plc->pitch_max = PBL_PLC_PITCH_MAX_US * (rate / 1000U) / 1000U;
  plc->window = WINDOW_MS * rate / 1000U;
  plc->join = JOIN_US * (rate / 1000U) / 1000U;
  plc->hold = HOLD_MS * rate / 1000U;
  plc->fade = FADE_MS * rate / 1000U;

  return 0;
}

static void prv_keep(struct pbl_plc *plc, const int16_t *samples, size_t count) {
  const size_t len = plc->history_len;

  if (count >= len) {
    memcpy(plc->history, &samples[count - len], len * sizeof(*samples));
    return;
  }

  memmove(plc->history, &plc->history[count], (len - count) * sizeof(*samples));
  memcpy(&plc->history[len - count], samples, count * sizeof(*samples));
}

// How alike the end of the history and what came a lag before it are, 0 if not at all
static float prv_likeness(const struct pbl_plc *plc, size_t lag, size_t window, size_t step) {
  const int16_t *end = &plc->history[plc->history_len - window];
  float cross = 0.0f;
  float energy = 0.0f;

  for (size_t i = 0U; i < window; i += step) {
    const float past = (float)end[(ptrdiff_t)i - (ptrdiff_t)lag];

    cross += (float)end[i] * past;
    energy += past * past;
  }

  if (cross <= 0.0f || energy < ENERGY_FLOOR * (float)window / (float)step) {
    return 0.0f;
  }

  return cross * cross / energy;
}

// The period the history repeats with the most: every other lag first, then the ones around
static size_t prv_pitch(const struct pbl_plc *plc) {
  const size_t window = plc->window;
  size_t best = plc->pitch_max;
  float best_likeness = 0.0f;
  size_t from, to;

  for (size_t lag = plc->pitch_min; lag <= plc->pitch_max; lag += 2U) {
    const float likeness = prv_likeness(plc, lag, window, 2U);

    if (likeness > best_likeness) {
      best_likeness = likeness;
      best = lag;
    }
  }

  from = best > plc->pitch_min ? best - 1U : best;
  to = best < plc->pitch_max ? best + 1U : best;
  best_likeness = 0.0f;
  for (size_t lag = from; lag <= to; lag++) {
    const float likeness = prv_likeness(plc, lag, window, 1U);

    if (likeness > best_likeness) {
      best_likeness = likeness;
      best = lag;
    }
  }

  return best;
}

// The start of a loss: the last period is set aside, to repeat.
static void prv_start(struct pbl_plc *plc) {
  const int16_t *end = &plc->history[plc->history_len];
  const size_t pitch = prv_pitch(plc);
  const size_t join = plc->join < pitch ? plc->join : pitch;

  for (size_t i = 0U; i < pitch; i++) {
    plc->period[i] = (float)end[(ptrdiff_t)i - (ptrdiff_t)pitch];
  }
  // The end of the period fades into what came before its start, which the start follows well
  for (size_t i = 0U; i < join; i++) {
    const float weight = (float)(i + 1U) / (float)(join + 1U);
    const float before = (float)end[(ptrdiff_t)i - (ptrdiff_t)(pitch + join)];

    plc->period[pitch - join + i] += weight * (before - plc->period[pitch - join + i]);
  }

  plc->pitch = pitch;
  plc->pos = 0U;
  // What went out last did not fade that way: the difference is taken up over the first join
  plc->step = (float)end[-1] - plc->period[pitch - 1U];
}

// The next sample of the period repeated, at the level the length of the loss leaves
static float prv_next(struct pbl_plc *plc) {
  float sample = 0.0f;

  if (plc->lost < plc->fade) {
    sample = plc->period[plc->pos];
    if (plc->lost < plc->join) {
      sample += plc->step * (float)(plc->join - plc->lost) / (float)(plc->join + 1U);
    }
    if (plc->lost > plc->hold) {
      sample *= (float)(plc->fade - plc->lost) / (float)(plc->fade - plc->hold);
    }
  }

  plc->pos = plc->pos + 1U < plc->pitch ? plc->pos + 1U : 0U;
  plc->lost++;

  return sample;
}

static int16_t prv_sample(float value) {
  if (value > (float)INT16_MAX) {
    return INT16_MAX;
  }
  if (value < (float)INT16_MIN) {
    return INT16_MIN;
  }

  return (int16_t)value;
}

void pbl_plc_good(struct pbl_plc *plc, int16_t *samples, size_t count) {
  if (plc->lost != 0U) {
    // The concealment goes on for the rise, then fades out as the samples that came fade in
    const size_t end = plc->rise + plc->join;

    for (size_t i = 0U; i < count && plc->joined < end; i++, plc->joined++) {
      const float repeated = prv_next(plc);
      float weight = 0.0f;

      if (plc->joined >= plc->rise) {
        weight = (float)(plc->joined - plc->rise + 1U) / (float)(plc->join + 1U);
      }
      samples[i] = prv_sample(repeated + weight * ((float)samples[i] - repeated));
    }
    if (plc->joined == end) {
      plc->lost = 0U;
      plc->joined = 0U;
    }
  }

  prv_keep(plc, samples, count);
}

void pbl_plc_lost(struct pbl_plc *plc, int16_t *samples, size_t count) {
  if (plc->lost == 0U) {
    prv_start(plc);
  }
  plc->joined = 0U;

  for (size_t i = 0U; i < count; i++) {
    samples[i] = prv_sample(prv_next(plc));
  }

  prv_keep(plc, samples, count);
}
