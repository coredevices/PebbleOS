/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <time.h>

// Write the wall clock to the RTC.
void rtc_sync_save(void);

// Get the range of times the RTC can hold, without writing it.
void rtc_sync_get_range(time_t *min, time_t *max);

// Write the wall clock to the RTC periodically from now on.
void rtc_sync_start(void);
