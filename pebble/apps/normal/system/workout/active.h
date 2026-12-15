/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "controller.h"

#include <pebble/services/activity/activity.h>

typedef struct WorkoutActiveWindow WorkoutActiveWindow;

WorkoutActiveWindow *workout_active_create_for_activity_type(ActivitySessionType type,
                                                             void *workout_data,
                                                             WorkoutController *workout_controller);

void workout_active_window_push(WorkoutActiveWindow *window);
