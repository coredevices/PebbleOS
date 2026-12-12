/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once
#include <pbl/wire/wire.h>

#include <pebble/applib/app_timer.h>
#include <pebble/applib/compass_service.h>
#include <pebble/core/pebble_tasks.h>

typedef struct {
  CompassHeading compass_filter;
  int32_t last_angle;
  CompassHeading heading_declination;

  AppTimer *peek_timer;
  CompassHeadingHandler compass_cb;

  struct pbl_wire_subscriber subscriber;
} CompassServiceConfig;
