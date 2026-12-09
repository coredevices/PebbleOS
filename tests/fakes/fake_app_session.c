/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/pp/session.h>

#include <pebble/services/app_session.h>

// The app's session is the one serving apps, over fake_session.c.
struct pbl_pp_session *app_session_get_current(void) {
  return pbl_pp_session_get_app();
}
