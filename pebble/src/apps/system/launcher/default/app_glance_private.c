/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/util/struct.h>

#include <pebble/apps/system/launcher/default/app_glance.h>
#include <pebble/graphics/ui/kino/kino_reel_custom.h>

GSize launcher_app_glance_get_size_for_reel(KinoReel *reel) {
  PBL_ASSERTN(reel->impl && (reel->impl->reel_type == KinoReelTypeCustom));
  LauncherAppGlance *glance = kino_reel_custom_get_data(reel);
  return PBL_NULL_SAFE_FIELD_ACCESS(glance, size, GSizeZero);
}
