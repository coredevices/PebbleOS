/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <pbl/kernel/compiler.h>
#include <pbl/util/uuid.h>

// State of the sleep summary pin, kept across reboots.
typedef struct SleepPinState {
  time_t last_triggered_utc; // Sleep exit time of the last pushed pin
  Uuid uuid;
  time_t first_enter_utc; // Sleep enter time of the last pushed pin
  int active_minutes;     // Active minutes since the pin was pushed
  bool removed;           // The user removed the pin
  bool notified;          // The notification was shown
  // Start of the sleep-day window this state belongs to. The summary notification fires at
  // most once per window, no matter how often the sleep bounds change within it.
  time_t window_utc;
} SleepPinState;

// SleepPinState as stored on flash, in the layout earlier firmware reads. Times are unsigned 32
// bits, widened when loaded. Older states had no window_utc; they don't restore.
typedef struct PBL_PACKED SleepPinStateStored {
  uint32_t last_triggered_utc;
  Uuid uuid;
  uint32_t first_enter_utc;
  int32_t active_minutes;
  uint8_t removed;
  uint8_t notified;
  uint8_t reserved[2]; // Padding of the struct earlier firmware stored as is
  uint32_t window_utc;
} SleepPinStateStored;
static_assert(sizeof(SleepPinStateStored) == 36, "SleepPinStateStored is persisted");
static_assert(offsetof(SleepPinStateStored, first_enter_utc) == 20 &&
                  offsetof(SleepPinStateStored, removed) == 28 &&
                  offsetof(SleepPinStateStored, window_utc) == 32,
              "SleepPinStateStored is persisted");

// UUID and time of the last activity summary pin, kept across reboots.
typedef struct SummaryPinLastState {
  time_t last_triggered_utc;
  Uuid uuid;
} SummaryPinLastState;

// SummaryPinLastState as stored on flash, in the layout earlier firmware reads. The time is
// unsigned 32 bits, widened when loaded.
typedef struct PBL_PACKED SummaryPinLastStateStored {
  uint32_t last_triggered_utc;
  Uuid uuid;
} SummaryPinLastStateStored;
static_assert(sizeof(SummaryPinLastStateStored) == 20, "SummaryPinLastStateStored is persisted");
