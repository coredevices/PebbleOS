/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/apps/system/launcher/default/app_glance.h>
#include <pebble/process_management/app_menu_data_source.h>

LauncherAppGlance *launcher_app_glance_notifications_create(const AppMenuNode *node);
