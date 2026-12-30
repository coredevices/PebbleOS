/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <time.h>

#include <pbl/util/time.h>

//! Longest strftime format accepted from apps, well beyond any reasonable one.
#define STRFTIME_FORMAT_MAX 256

//! Formats a time like strftime() in a locale.
//! @param locale Locale name, or NULL for the system one.
size_t localized_strftime(char *restrict s, size_t maxsize, const char *restrict format,
                          const struct pbl_tm *restrict tim_p, const char *locale);

//! Converts a local time like mktime(), resolving an unknown DST state from the wall time, and
//! fills in the normalized fields and the time zone of @p tb.
time_t pbl_std_mktime(struct pbl_tm *tb);
