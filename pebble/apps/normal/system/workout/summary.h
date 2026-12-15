/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/services/activity/activity.h>

typedef void (*StartWorkoutCallback)(ActivitySessionType type);
typedef void (*SelectWorkoutCallback)(ActivitySessionType type);

typedef struct WorkoutSummaryWindow WorkoutSummaryWindow;

WorkoutSummaryWindow *workout_summary_window_create(ActivitySessionType activity_type,
                                                    StartWorkoutCallback start_workout_cb,
                                                    SelectWorkoutCallback select_workout_cb);

void workout_summary_window_push(WorkoutSummaryWindow *window);

void workout_summary_window_remove(WorkoutSummaryWindow *summary_window);
