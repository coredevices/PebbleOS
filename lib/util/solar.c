/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/util/solar.h>
#include <pbl/util/trig.h>

static int32_t prv_angle_from_cdeg(int32_t cdeg) {
  int32_t angle = (int32_t)(((int64_t)cdeg * TRIG_MAX_ANGLE) / 36000) % TRIG_MAX_ANGLE;
  return (angle < 0) ? angle + TRIG_MAX_ANGLE : angle;
}

PblSolarDay pbl_solar_day(int day_of_year) {
  const int b_cdeg = (36000 * (day_of_year - 81)) / 365; // B = (360/365)*(N-81), deg*100
  const int32_t sin_b = sin_lookup(prv_angle_from_cdeg(b_cdeg));
  const int32_t cos_b = cos_lookup(prv_angle_from_cdeg(b_cdeg));
  const int32_t sin_2b = sin_lookup(prv_angle_from_cdeg(2 * b_cdeg));

  return (PblSolarDay){
    .declination_cdeg = (int32_t)(((int64_t)2345 * sin_b) / TRIG_MAX_RATIO), // 23.45*sin(B)
    .eot_m1000 =
        (int32_t)(((int64_t)9870 * sin_2b - (int64_t)7530 * cos_b - (int64_t)1500 * sin_b) /
                  TRIG_MAX_RATIO),
  };
}

int32_t pbl_solar_elevation_sine(int16_t lat_e2, int16_t lon_e2, int day_of_year, int utc_minute) {
  const PblSolarDay day = pbl_solar_day(day_of_year);
  // True solar time is UTC plus 4 minutes per degree east plus the equation of time, and the hour
  // angle is a quarter degree per minute from solar noon.
  const int32_t solar_m1000 = utc_minute * 1000 + 40 * lon_e2 + day.eot_m1000;
  const int32_t hour_angle_cdeg = solar_m1000 / 40 - 18000;

  const int32_t lat = prv_angle_from_cdeg(lat_e2);
  const int32_t dec = prv_angle_from_cdeg(day.declination_cdeg);
  const int64_t sines = (int64_t)sin_lookup(lat) * sin_lookup(dec) / TRIG_MAX_RATIO;
  const int64_t cosines = (int64_t)cos_lookup(lat) * cos_lookup(dec) / TRIG_MAX_RATIO;
  return (int32_t)(sines +
                   cosines * cos_lookup(prv_angle_from_cdeg(hour_angle_cdeg)) / TRIG_MAX_RATIO);
}

int pbl_solar_noon_utc_minute(int16_t lon_e2, int day_of_year) {
  const PblSolarDay day = pbl_solar_day(day_of_year);
  const int32_t noon_m1000 = 720 * 1000 - 40 * lon_e2 - day.eot_m1000;
  return ((noon_m1000 / 1000) + 1440) % 1440;
}

bool pbl_solar_half_day(int16_t lat_e2, int16_t lon_e2, int day_of_year, int32_t sine,
                        int *half_minutes) {
  const int noon = pbl_solar_noon_utc_minute(lon_e2, day_of_year);
  int above = 0;
  int below = 720;
  if (pbl_solar_elevation_sine(lat_e2, lon_e2, day_of_year, noon + above) <= sine ||
      pbl_solar_elevation_sine(lat_e2, lon_e2, day_of_year, noon + below) >= sine) {
    return false;
  }
  // The elevation only falls between noon and midnight, so bisect for the crossing
  while (below - above > 1) {
    const int middle = (above + below) / 2;
    if (pbl_solar_elevation_sine(lat_e2, lon_e2, day_of_year, noon + middle) > sine) {
      above = middle;
    } else {
      below = middle;
    }
  }
  *half_minutes = above;
  return true;
}
