/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/weather/weather_service.h>

PBL_WEAK struct pbl_wire_channel weather_chan;

WeatherLocationForecast *PBL_WEAK weather_service_create_default_forecast(void) {
  return nullptr;
}

void PBL_WEAK weather_service_destroy_default_forecast(WeatherLocationForecast *forecast) {
}
