/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/applib/graphics/gdraw_command_image.h>

GDrawCommandImage *weather_app_resource_create_cloud(void);
GDrawCommandImage *weather_app_resource_create_sun(void);

GDrawCommandImage *weather_app_resource_create_cloud_25px(void);
GDrawCommandImage *weather_app_resource_create_sun_25px(void);
