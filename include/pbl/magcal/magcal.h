/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * @defgroup magcal Magnetometer calibration
 * @ingroup lib
 * @brief Online hard and soft iron calibration of a magnetometer.
 *
 * Samples are binned by direction, keeping the latest one of each bin, so that orientations held
 * for long do not outweigh the others. Once enough directions are covered, a sphere fit gives the
 * hard iron offset and the field strength, and with more an ellipsoid fit adds the soft iron
 * correction, kept only if it fits clearly better. A fit is rejected when the samples are close to
 * a plane, the field is implausible, the correction is too anisotropic or the samples are too far
 * from it. Each refit also checks the current calibration against the same samples: when it no
 * longer fits and nothing else does, the samples are dropped and collected again, as they are
 * when samples keep landing far off the field.
 *
 * Samples are in any unit, the one the limits of the configuration are in.
 *
 * @code{.c}
 * static const struct pbl_magcal_config s_config = PBL_MAGCAL_CONFIG_EARTH_UT;
 * static struct pbl_magcal s_cal;
 *
 * pbl_magcal_init(&s_cal, &s_config, nullptr);
 *
 * // For every sample, in microtesla
 * pbl_magcal_add(&s_cal, raw);
 * pbl_magcal_apply(pbl_magcal_get_params(&s_cal), raw, corrected);
 * @endcode
 * @{
 */

/** @brief Number of direction bins: 6 cube faces of 3x3 cells. */
#define PBL_MAGCAL_BINS 54U

/** @brief Limits for the Earth's field, in microtesla. */
#define PBL_MAGCAL_CONFIG_EARTH_UT \
  {                                \
    .field_min = 15.0f,            \
    .field_max = 90.0f,            \
    .min_radius = 5.0f,            \
  }

/** @brief Limits of a calibrator, in the unit of the samples. */
struct pbl_magcal_config {
  /** Lowest plausible field strength. */
  float field_min;
  /** Highest plausible field strength. */
  float field_max;
  /** Samples closer than this to the center say nothing about the direction and are ignored. */
  float min_radius;
};

/** @brief A calibration: corrected = soft * (raw - offset). */
struct pbl_magcal_params {
  /** Hard iron offset. */
  float offset[3];
  /** Soft iron correction, symmetric. */
  float soft[3][3];
  /** Field strength the corrected samples lie at. */
  float field;
  /** RMS of the relative deviation from @c field over the samples it was last checked on. */
  float error;
  /** Model: 4 parameters for hard iron only, 10 with soft iron, 0 for none. */
  uint8_t order;
};

/** @brief Online calibrator. */
struct pbl_magcal {
  /** @cond INTERNAL_HIDDEN */
  const struct pbl_magcal_config *config;
  float bins[PBL_MAGCAL_BINS][3];
  uint64_t filled;
  uint8_t num_filled;
  uint8_t pending;
  uint8_t off_field;
  bool verified;
  bool stale;
  float min[3];
  float max[3];
  struct pbl_magcal_params params;
  /** @endcond */
};

/**
 * @brief Start a calibrator.
 *
 * @param mc Calibrator.
 * @param config Limits, kept until the calibrator is no longer used.
 * @param saved Calibration to start from, or NULL. It is ignored unless its model is known, its
 *              values finite and its field within the limits, and is checked against the
 *              samples on the next refit.
 */
void pbl_magcal_init(struct pbl_magcal *mc, const struct pbl_magcal_config *config,
                     const struct pbl_magcal_params *saved);

/**
 * @brief Drop the collected samples, keeping the calibration.
 *
 * @param mc Calibrator.
 */
void pbl_magcal_reset(struct pbl_magcal *mc);

/**
 * @brief Add a sample, refitting once enough new directions came in.
 *
 * @param mc Calibrator.
 * @param m Raw sample.
 * @return True if the calibration was replaced.
 */
bool pbl_magcal_add(struct pbl_magcal *mc, const float m[3]);

/**
 * @brief Get the current calibration.
 *
 * @param mc Calibrator.
 * @return Calibration, of order 0 while there is none.
 */
const struct pbl_magcal_params *pbl_magcal_get_params(const struct pbl_magcal *mc);

/**
 * @brief Check whether the current calibration was fit or checked on samples since init.
 *
 * @param mc Calibrator.
 * @return True once it was, false for a saved calibration not checked yet.
 */
bool pbl_magcal_is_verified(const struct pbl_magcal *mc);

/**
 * @brief Count the directions covered by the collected samples.
 *
 * @param mc Calibrator.
 * @return Bins filled, up to @ref PBL_MAGCAL_BINS.
 */
uint8_t pbl_magcal_get_coverage(const struct pbl_magcal *mc);

/**
 * @brief Correct a sample.
 *
 * @param params Calibration.
 * @param m Raw sample.
 * @param[out] out Corrected sample.
 */
void pbl_magcal_apply(const struct pbl_magcal_params *params, const float m[3], float out[3]);

/**
 * @brief Get the relative deviation of a corrected sample from the field.
 *
 * @param params Calibration, of a non-zero order.
 * @param m Raw sample.
 * @return Deviation, 0 when on the field sphere.
 */
float pbl_magcal_deviation(const struct pbl_magcal_params *params, const float m[3]);

/** @} */
