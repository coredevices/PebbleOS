/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <math.h>

#include <pbl/util/freq_track.h>

#include <pbl_test.h>

#define F0     9658.0f
#define GATE_S (2000.0f / F0)

static const struct pbl_freq_track_params s_params = {
  .wfm = 7.2e-6f,
  .wander = 8e-6f,
  .rw = 1.1e-6f,
  .reject_sigma = 5.0f,
  .max_rejects = 3,
};

static struct pbl_freq_track s_ft;

PBL_TEST_SETUP(freq_track) {
  pbl_freq_track_init(&s_ft, &s_params);
}

PBL_TEST(freq_track, first_measurement_seeds) {
  pbl_test_assert(pbl_freq_track_get(&s_ft) == 0.0f);
  pbl_test_assert_eq(pbl_freq_track_update(&s_ft, F0, GATE_S, 0U), 0);
  pbl_test_assert(pbl_freq_track_get(&s_ft) == F0);
}

// Gain and posterior deviation converge to the Riccati steady state: K = 0.379 and 10.9 ppm for
// a 2000-cycle gate once a minute.
PBL_TEST(freq_track, steady_state) {
  uint64_t t_ms = 0U;
  float before;
  float k;

  for (int i = 0; i < 100; i++, t_ms += 60000U) {
    pbl_test_assert_eq(pbl_freq_track_update(&s_ft, F0, GATE_S, t_ms), 0);
  }
  pbl_test_assert(fabsf(pbl_freq_track_get_dev(&s_ft) - 10.9e-6f) < 0.1e-6f);

  before = pbl_freq_track_get(&s_ft);
  pbl_test_assert_eq(pbl_freq_track_update(&s_ft, F0 * (1.0f + 50e-6f), GATE_S, t_ms), 0);
  k = (pbl_freq_track_get(&s_ft) - before) / (F0 * 50e-6f);
  pbl_test_assert(fabsf(k - 0.379f) < 0.002f);
}

PBL_TEST(freq_track, rejects_then_restarts) {
  const float far = F0 * (1.0f + 500e-6f);
  uint64_t t_ms = 0U;

  for (int i = 0; i < 10; i++, t_ms += 60000U) {
    pbl_freq_track_update(&s_ft, F0, GATE_S, t_ms);
  }

  for (int i = 0; i < 3; i++, t_ms += 60000U) {
    pbl_test_assert_eq(pbl_freq_track_update(&s_ft, far, GATE_S, t_ms), -ERANGE);
    pbl_test_assert(pbl_freq_track_get(&s_ft) == F0);
  }
  pbl_test_assert_eq(pbl_freq_track_update(&s_ft, far, GATE_S, t_ms), 0);
  pbl_test_assert(pbl_freq_track_get(&s_ft) == far);
}

PBL_TEST(freq_track, isolated_outlier) {
  uint64_t t_ms = 0U;

  for (int i = 0; i < 10; i++, t_ms += 60000U) {
    pbl_freq_track_update(&s_ft, F0, GATE_S, t_ms);
  }
  pbl_test_assert_eq(pbl_freq_track_update(&s_ft, F0 * 1.001f, GATE_S, t_ms), -ERANGE);
  t_ms += 60000U;
  pbl_test_assert_eq(pbl_freq_track_update(&s_ft, F0, GATE_S, t_ms), 0);
  pbl_test_assert(pbl_freq_track_get(&s_ft) == F0);
}

PBL_TEST(freq_track, seed) {
  pbl_freq_track_seed(&s_ft, F0, GATE_S, 1000U);
  pbl_test_assert(pbl_freq_track_get(&s_ft) == F0);
  pbl_test_assert_eq(pbl_freq_track_update(&s_ft, F0 * (1.0f + 20e-6f), GATE_S, 61000U), 0);
  pbl_test_assert(pbl_freq_track_get(&s_ft) > F0);
  pbl_test_assert(pbl_freq_track_get(&s_ft) < F0 * (1.0f + 20e-6f));
}
