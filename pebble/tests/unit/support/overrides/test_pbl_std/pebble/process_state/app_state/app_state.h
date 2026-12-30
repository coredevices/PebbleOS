/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <time.h>

#include <pebble/applib/pbl_std/locale.h>

struct pbl_tm *app_state_get_gmtime_tm(void);
struct pbl_tm *app_state_get_localtime_tm(void);
char *app_state_get_localtime_zone(void);

LocaleInfo *app_state_get_locale_info(void);

typedef int AppStateInitParams;
typedef struct {
  char _unused;
} TextRenderState;
