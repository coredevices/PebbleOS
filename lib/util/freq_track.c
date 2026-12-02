/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <math.h>
#include <stdint.h>

#include <pbl/util/freq_track.h>
#include <pbl/util/math.h>

// Measurement variance, fractional.
static float prv_meas_var(const struct pbl_freq_track_params *params, float gate_s) {
  return params->wfm * params->wfm / gate_s + params->wander * params->wander;
}

void pbl_freq_track_init(struct pbl_freq_track *ft, const struct pbl_freq_track_params *params) {
  *ft = (struct pbl_freq_track){.params = params};
}

void pbl_freq_track_seed(struct pbl_freq_track *ft, float hz, float gate_s, uint64_t t_ms) {
  ft->f0 = hz;
  ft->x = 0.0f;
  ft->p = prv_meas_var(ft->params, gate_s);
  ft->t_ms = t_ms;
  ft->rejects = 0U;
}

int pbl_freq_track_update(struct pbl_freq_track *ft, float hz, float gate_s, uint64_t t_ms) {
  const struct pbl_freq_track_params *params = ft->params;
  // 32-bit, as a 64-bit conversion to float is not done in hardware.
  uint32_t dt_ms = (uint32_t)PBL_MIN(t_ms - ft->t_ms, UINT32_MAX);
  float r = prv_meas_var(params, gate_s);
  float p;
  float innov;
  float k;

  if (ft->f0 <= 0.0f) {
    pbl_freq_track_seed(ft, hz, gate_s, t_ms);
    return 0;
  }

  p = ft->p + params->rw * params->rw * (float)dt_ms / 1000.0f;
  innov = (hz - ft->f0) / ft->f0 - ft->x;
  ft->t_ms = t_ms;

  if (innov * innov > params->reject_sigma * params->reject_sigma * (p + r)) {
    if (ft->rejects < params->max_rejects) {
      ft->rejects++;
      ft->p = p;
      return -ERANGE;
    }
    // Persistently away: start over from the measurement.
    pbl_freq_track_seed(ft, hz, gate_s, t_ms);
    return 0;
  }

  k = p / (p + r);
  ft->x += k * innov;
  ft->p = (1.0f - k) * p;
  ft->rejects = 0U;

  return 0;
}

float pbl_freq_track_get(const struct pbl_freq_track *ft) {
  return ft->f0 + ft->f0 * ft->x;
}

float pbl_freq_track_get_dev(const struct pbl_freq_track *ft) {
  return (ft->f0 > 0.0f) ? sqrtf(ft->p) / (1.0f + ft->x) : 0.0f;
}
