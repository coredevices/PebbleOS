/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pebble/ui/dialogs/dialog.h>
#include <pebble/ui/preferred_durations.h>

uint32_t preferred_result_display_duration(void) {
  return DIALOG_TIMEOUT_DEFAULT;
}
