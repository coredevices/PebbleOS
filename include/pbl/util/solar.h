/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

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
