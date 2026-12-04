/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <math.h>
#include <string.h>

#include <pbl/magcal/magcal.h>
#include <pbl/util/math.h>

// Bins filled before each model is tried
#define MIN_BINS_4  12U
#define MIN_BINS_10 30U

// New bin samples between fits
#define FIT_EVERY 6U

// Largest soft iron gain over the smallest
#define MAX_ANISOTROPY 1.6f

// Worst fit kept at all
#define MAX_ERROR 0.15f

// Samples off the field by more than MAX_ERROR, net of those on it, after which the calibration
// is no longer trusted to bin around
#define MAX_OFF_FIELD 48U

// Smallest over largest spread of the samples, for hard iron only and for soft iron
#define MIN_SPREAD_4  0.05f
#define MIN_SPREAD_10 0.15f

// Improvement needed to replace a calibration, or a lower model: relative, and above the noise
#define BETTER       0.9f
#define BETTER_FLOOR 0.003f

#define MAX_PARAMS 9

// The samples of the bins, centered on their mean and scaled to unit RMS radius for float
// precision
struct prv_points {
  const struct pbl_magcal *mc;
  float center[3];
  float scale;
  uint32_t n;
};

static inline float prv_abs(float x) {
  return (x < 0.0f) ? -x : x;
}

static float prv_min3(const float a[3][3]) {
  return PBL_MIN(a[0][0], PBL_MIN(a[1][1], a[2][2]));
}

static float prv_max3(const float a[3][3]) {
  return PBL_MAX(a[0][0], PBL_MAX(a[1][1], a[2][2]));
}

static void prv_identity(float m[3][3]) {
  memset(m, 0, sizeof(float[3][3]));
  m[0][0] = m[1][1] = m[2][2] = 1.0f;
}

void pbl_magcal_apply(const struct pbl_magcal_params *params, const float m[3], float out[3]) {
  float d[3];

  for (int i = 0; i < 3; i++) {
    d[i] = m[i] - params->offset[i];
  }

  for (int i = 0; i < 3; i++) {
    out[i] = params->soft[i][0] * d[0] + params->soft[i][1] * d[1] + params->soft[i][2] * d[2];
  }
}

float pbl_magcal_deviation(const struct pbl_magcal_params *params, const float m[3]) {
  float out[3];

  pbl_magcal_apply(params, m, out);

  return sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]) / params->field - 1.0f;
}

const struct pbl_magcal_params *pbl_magcal_get_params(const struct pbl_magcal *mc) {
  return &mc->params;
}

bool pbl_magcal_is_verified(const struct pbl_magcal *mc) {
  return mc->verified;
}

uint8_t pbl_magcal_get_coverage(const struct pbl_magcal *mc) {
  return mc->num_filled;
}

void pbl_magcal_reset(struct pbl_magcal *mc) {
  mc->filled = 0U;
  mc->num_filled = 0U;
  mc->pending = 0U;
  mc->off_field = 0U;
  for (int i = 0; i < 3; i++) {
    mc->min[i] = INFINITY;
    mc->max[i] = -INFINITY;
  }
}

static bool prv_finite(const float *v, size_t n) {
  for (size_t i = 0U; i < n; i++) {
    if (!isfinite(v[i])) {
      return false;
    }
  }

  return true;
}

// A saved calibration may come back corrupted: anything not finite would stick, failing every
// comparison
static bool prv_valid(const struct pbl_magcal *mc, const struct pbl_magcal_params *p) {
  return p != nullptr && (p->order == 4U || p->order == 10U) && prv_finite(p->offset, 3U) &&
         prv_finite(&p->soft[0][0], 9U) && isfinite(p->error) && p->error >= 0.0f &&
         p->soft[0][0] > 0.0f && p->soft[1][1] > 0.0f && p->soft[2][2] > 0.0f &&
         p->field >= mc->config->field_min && p->field <= mc->config->field_max;
}

void pbl_magcal_init(struct pbl_magcal *mc, const struct pbl_magcal_config *config,
                     const struct pbl_magcal_params *saved) {
  memset(mc, 0, sizeof(*mc));
  mc->config = config;
  pbl_magcal_reset(mc);

  if (prv_valid(mc, saved)) {
    mc->params = *saved;
  } else {
    prv_identity(mc->params.soft);
  }
}

// Jacobi eigenvalue iteration on a symmetric 3x3 matrix: a is diagonalized in place, the
// eigenvectors are the columns of v
static void prv_eigen3(float a[3][3], float v[3][3]) {
  prv_identity(v);

  for (int sweep = 0; sweep < 12; sweep++) {
    float off = prv_abs(a[0][1]) + prv_abs(a[0][2]) + prv_abs(a[1][2]);

    if (off < 1e-9f) {
      return;
    }

    for (int p = 0; p < 2; p++) {
      for (int q = p + 1; q < 3; q++) {
        if (prv_abs(a[p][q]) < 1e-12f) {
          continue;
        }

        float theta = (a[q][q] - a[p][p]) / (2.0f * a[p][q]);
        float t = ((theta >= 0.0f) ? 1.0f : -1.0f) / (prv_abs(theta) + sqrtf(theta * theta + 1.0f));
        float cs = 1.0f / sqrtf(t * t + 1.0f);
        float sn = t * cs;

        for (int k = 0; k < 3; k++) {
          float akp = a[k][p];
          float akq = a[k][q];
          a[k][p] = cs * akp - sn * akq;
          a[k][q] = sn * akp + cs * akq;
        }
        for (int k = 0; k < 3; k++) {
          float apk = a[p][k];
          float aqk = a[q][k];
          a[p][k] = cs * apk - sn * aqk;
          a[q][k] = sn * apk + cs * aqk;
        }
        for (int k = 0; k < 3; k++) {
          float vkp = v[k][p];
          float vkq = v[k][q];
          v[k][p] = cs * vkp - sn * vkq;
          v[k][q] = sn * vkp + cs * vkq;
        }
      }
    }
  }
}

// Least squares through the normal equations: rows of n terms against a target
struct prv_lsq {
  float m[MAX_PARAMS][MAX_PARAMS + 1];
  int n;
};

static void prv_lsq_row(struct prv_lsq *l, const float *row, float target) {
  for (int i = 0; i < l->n; i++) {
    for (int j = 0; j < l->n; j++) {
      l->m[i][j] += row[i] * row[j];
    }
    l->m[i][l->n] += row[i] * target;
  }
}

// Gaussian elimination with partial pivoting; the solution ends up in x
static bool prv_lsq_solve(struct prv_lsq *l, float *x) {
  const int n = l->n;

  for (int col = 0; col < n; col++) {
    int pivot = col;

    for (int r = col + 1; r < n; r++) {
      if (prv_abs(l->m[r][col]) > prv_abs(l->m[pivot][col])) {
        pivot = r;
      }
    }

    if (prv_abs(l->m[pivot][col]) < 1e-9f) {
      return false;
    }

    if (pivot != col) {
      for (int k = 0; k <= n; k++) {
        float tmp = l->m[col][k];
        l->m[col][k] = l->m[pivot][k];
        l->m[pivot][k] = tmp;
      }
    }

    for (int r = col + 1; r < n; r++) {
      float f = l->m[r][col] / l->m[col][col];
      for (int k = col; k <= n; k++) {
        l->m[r][k] -= f * l->m[col][k];
      }
    }
  }

  for (int r = n - 1; r >= 0; r--) {
    float s = l->m[r][n];
    for (int k = r + 1; k < n; k++) {
      s -= l->m[r][k] * x[k];
    }
    x[r] = s / l->m[r][r];
  }

  return true;
}

static void prv_points(const struct pbl_magcal *mc, struct prv_points *pts) {
  float sq = 0.0f;

  pts->mc = mc;
  pts->n = 0U;
  memset(pts->center, 0, sizeof(pts->center));

  for (uint32_t b = 0U; b < PBL_MAGCAL_BINS; b++) {
    if ((mc->filled & (1ULL << b)) != 0U) {
      for (int i = 0; i < 3; i++) {
        pts->center[i] += mc->bins[b][i];
      }
      pts->n++;
    }
  }

  for (int i = 0; i < 3; i++) {
    pts->center[i] /= (float)pts->n;
  }

  for (uint32_t b = 0U; b < PBL_MAGCAL_BINS; b++) {
    if ((mc->filled & (1ULL << b)) != 0U) {
      for (int i = 0; i < 3; i++) {
        float d = mc->bins[b][i] - pts->center[i];
        sq += d * d;
      }
    }
  }

  pts->scale = sqrtf(sq / (float)pts->n);
  if (pts->scale <= 0.0f) {
    pts->scale = 1.0f;
  }
}

// The normalized sample of a bin, false if it has none
static bool prv_point(const struct prv_points *pts, uint32_t b, float p[3]) {
  if ((pts->mc->filled & (1ULL << b)) == 0U) {
    return false;
  }

  for (int i = 0; i < 3; i++) {
    p[i] = (pts->mc->bins[b][i] - pts->center[i]) / pts->scale;
  }

  return true;
}

// Smallest over largest eigenvalue of the sample covariance: 0 when they are coplanar
static float prv_spread(const struct prv_points *pts) {
  float cov[3][3] = {};
  float v[3][3];

  for (uint32_t b = 0U; b < PBL_MAGCAL_BINS; b++) {
    float p[3];

    if (!prv_point(pts, b, p)) {
      continue;
    }
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < 3; j++) {
        cov[i][j] += p[i] * p[j];
      }
    }
  }

  prv_eigen3(cov, v);

  float lo = prv_min3(cov);
  float hi = prv_max3(cov);

  return (hi > 0.0f) ? lo / hi : 0.0f;
}

// Model fits in normalized coordinates: center v, gains w, field b
static bool prv_fit_4(const struct prv_points *pts, struct pbl_magcal_params *out) {
  struct prv_lsq l = {.n = 4};
  float x[4];

  for (uint32_t b = 0U; b < PBL_MAGCAL_BINS; b++) {
    float p[3];

    if (!prv_point(pts, b, p)) {
      continue;
    }
    const float row[4] = {p[0], p[1], p[2], 1.0f};
    prv_lsq_row(&l, row, p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
  }

  if (!prv_lsq_solve(&l, x)) {
    return false;
  }

  float r2 = x[3];
  for (int i = 0; i < 3; i++) {
    out->offset[i] = x[i] / 2.0f;
    r2 += out->offset[i] * out->offset[i];
  }

  if (r2 <= 0.0f) {
    return false;
  }

  out->field = sqrtf(r2);
  prv_identity(out->soft);

  return true;
}

static bool prv_fit_10(const struct prv_points *pts, struct pbl_magcal_params *out) {
  struct prv_lsq l = {.n = 9};
  float x[9];
  float q[3][3];
  float v[3][3];

  for (uint32_t b = 0U; b < PBL_MAGCAL_BINS; b++) {
    float p[3];

    if (!prv_point(pts, b, p)) {
      continue;
    }
    const float row[9] = {
      p[0] * p[0],        p[1] * p[1], p[2] * p[2], 2.0f * p[0] * p[1], 2.0f * p[0] * p[2],
      2.0f * p[1] * p[2], 2.0f * p[0], 2.0f * p[1], 2.0f * p[2],
    };
    prv_lsq_row(&l, row, 1.0f);
  }

  if (!prv_lsq_solve(&l, x)) {
    return false;
  }

  const float m[3][3] = {{x[0], x[3], x[4]}, {x[3], x[1], x[5]}, {x[4], x[5], x[2]}};

  // Center: m v = -u
  struct prv_lsq c = {.n = 3};
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      c.m[i][j] = m[i][j];
    }
    c.m[i][3] = -x[6 + i];
  }

  if (!prv_lsq_solve(&c, out->offset)) {
    return false;
  }

  float k = 1.0f;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      k += out->offset[i] * m[i][j] * out->offset[j];
    }
  }

  if (k <= 0.0f) {
    return false;
  }

  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      q[i][j] = m[i][j] / k;
    }
  }

  prv_eigen3(q, v);

  float s[3];
  float lo = INFINITY;
  float hi = 0.0f;
  out->field = 0.0f;
  for (int i = 0; i < 3; i++) {
    if (q[i][i] <= 0.0f) {
      return false;
    }
    s[i] = sqrtf(q[i][i]);
    out->field += 1.0f / (3.0f * s[i]);
    lo = PBL_MIN(lo, s[i]);
    hi = PBL_MAX(hi, s[i]);
  }

  if (hi > lo * MAX_ANISOTROPY) {
    return false;
  }

  // soft = field * q^(1/2)
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      float acc = 0.0f;
      for (int e = 0; e < 3; e++) {
        acc += v[i][e] * s[e] * v[j][e];
      }
      out->soft[i][j] = out->field * acc;
    }
  }

  return true;
}

// RMS of the relative deviation from the field over the samples
static float prv_error(const struct pbl_magcal_params *params, const struct prv_points *pts) {
  float sum = 0.0f;

  for (uint32_t b = 0U; b < PBL_MAGCAL_BINS; b++) {
    if ((pts->mc->filled & (1ULL << b)) != 0U) {
      float dev = pbl_magcal_deviation(params, pts->mc->bins[b]);
      sum += dev * dev;
    }
  }

  return sqrtf(sum / (float)pts->n);
}

// Fit a model, back to the unit of the samples, checked for plausibility
static bool prv_fit(const struct prv_points *pts, uint8_t order, struct pbl_magcal_params *out) {
  bool ok;

  switch (order) {
    case 4:
      ok = prv_fit_4(pts, out);
      break;
    default:
      ok = prv_fit_10(pts, out);
      break;
  }

  if (!ok) {
    return false;
  }

  for (int i = 0; i < 3; i++) {
    out->offset[i] = pts->center[i] + out->offset[i] * pts->scale;
  }
  out->field *= pts->scale;
  out->order = order;

  if (out->field < pts->mc->config->field_min || out->field > pts->mc->config->field_max) {
    return false;
  }

  out->error = prv_error(out, pts);

  return out->error <= MAX_ERROR;
}

static bool prv_better(float error, float than) {
  return error < than * BETTER && error < than - BETTER_FLOOR;
}

static bool prv_refit(struct pbl_magcal *mc) {
  static const struct {
    uint8_t order;
    uint8_t min_bins;
    float min_spread;
  } models[] = {
    {4U, MIN_BINS_4, MIN_SPREAD_4},
    {10U, MIN_BINS_10, MIN_SPREAD_10},
  };
  struct prv_points pts;
  struct pbl_magcal_params best = {};
  struct pbl_magcal_params cand;

  if (mc->num_filled < MIN_BINS_4) {
    return false;
  }

  prv_points(mc, &pts);
  float spread = prv_spread(&pts);

  for (size_t i = 0U; i < sizeof(models) / sizeof(models[0]); i++) {
    if (mc->num_filled < models[i].min_bins || spread < models[i].min_spread) {
      break;
    }
    // A model with more parameters has to earn its keep
    if (prv_fit(&pts, models[i].order, &cand) &&
        (best.order == 0U || prv_better(cand.error, best.error))) {
      best = cand;
    }
  }

  // The current calibration is judged on the same samples, so it is replaced if things changed
  if (mc->params.order != 0U) {
    mc->params.error = prv_error(&mc->params, &pts);
    mc->verified = true;
  }

  if (best.order == 0U || (mc->params.order != 0U && !prv_better(best.error, mc->params.error))) {
    // Samples off the calibration, that fit nothing better, mix two environments: start over,
    // binning around the samples rather than the calibration
    mc->stale = mc->params.order != 0U && mc->params.error > MAX_ERROR;
    if (mc->stale) {
      pbl_magcal_reset(mc);
    }
    return false;
  }

  mc->params = best;
  mc->verified = true;
  mc->stale = false;

  return true;
}

static int prv_bin(const float v[3]) {
  int dom = 0;

  for (int i = 1; i < 3; i++) {
    if (prv_abs(v[i]) > prv_abs(v[dom])) {
      dom = i;
    }
  }

  float third = prv_abs(v[dom]) / 3.0f;
  float va = v[(dom + 1) % 3];
  float vb = v[(dom + 2) % 3];
  int face = dom * 2 + ((v[dom] < 0.0f) ? 1 : 0);
  int a = (va >= -third) + (va > third);
  int b = (vb >= -third) + (vb > third);

  return face * 9 + a * 3 + b;
}

bool pbl_magcal_add(struct pbl_magcal *mc, const float m[3]) {
  float center[3];
  float v[3];
  float r2 = 0.0f;

  // Samples binned around an offset far from the current one cover only a few bins, too few to
  // refit: when they keep landing off the field, bin around the samples instead
  if (mc->params.order != 0U && !mc->stale) {
    if (prv_abs(pbl_magcal_deviation(&mc->params, m)) <= MAX_ERROR) {
      mc->off_field -= (mc->off_field > 0U) ? 1U : 0U;
    } else if (++mc->off_field >= MAX_OFF_FIELD) {
      mc->stale = true;
      pbl_magcal_reset(mc);
    }
  }

  for (int i = 0; i < 3; i++) {
    mc->min[i] = PBL_MIN(mc->min[i], m[i]);
    mc->max[i] = PBL_MAX(mc->max[i], m[i]);
    center[i] = (mc->params.order != 0U && !mc->stale) ? mc->params.offset[i]
                                                       : (mc->min[i] + mc->max[i]) / 2.0f;
    v[i] = m[i] - center[i];
    r2 += v[i] * v[i];
  }

  if (r2 < mc->config->min_radius * mc->config->min_radius) {
    return false;
  }

  int b = prv_bin(v);
  if ((mc->filled & (1ULL << b)) == 0U) {
    mc->filled |= 1ULL << b;
    mc->num_filled++;
  }
  for (int i = 0; i < 3; i++) {
    mc->bins[b][i] = m[i];
  }

  if (++mc->pending < FIT_EVERY) {
    return false;
  }

  mc->pending = 0U;

  return prv_refit(mc);
}
