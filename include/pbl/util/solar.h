/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

//! The sun's declination and the equation of time for one day.
typedef struct PblSolarDay {
  int32_t declination_cdeg; //!< degrees * 100
  int32_t eot_m1000;        //!< minutes * 1000
} PblSolarDay;

//! @param day_of_year 1 to 366
PblSolarDay pbl_solar_day(int day_of_year);

//! Sine of the sun's elevation, scaled by TRIG_MAX_RATIO.
//! @param lat_e2 latitude in degrees * 100
//! @param lon_e2 longitude in degrees * 100, east positive
//! @param day_of_year 1 to 366
//! @param utc_minute minute of the day in UTC
int32_t pbl_solar_elevation_sine(int16_t lat_e2, int16_t lon_e2, int day_of_year, int utc_minute);

//! @return the UTC minute of the day of solar noon
int pbl_solar_noon_utc_minute(int16_t lon_e2, int day_of_year);

//! How long either side of solar noon the sun stays above an elevation.
//! @param lat_e2 latitude in degrees * 100
//! @param lon_e2 longitude in degrees * 100, east positive
//! @param day_of_year 1 to 366
//! @param sine sine of the elevation, scaled by TRIG_MAX_RATIO
//! @param[out] half_minutes minutes from solar noon to the crossing
//! @return false if the sun does not cross that elevation on this day
bool pbl_solar_half_day(int16_t lat_e2, int16_t lon_e2, int day_of_year, int32_t sine,
                        int *half_minutes);
