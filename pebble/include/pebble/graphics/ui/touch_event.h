/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/api/touch_service.h>

static_assert(sizeof(TouchEvent) <= 9, "TouchEvent is part of the app ABI");
