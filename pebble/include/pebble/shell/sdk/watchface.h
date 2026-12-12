/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/process_management/app_install_types.h>
#include <pebble/services/compositor/compositor.h>

void watchface_init(void);

void watchface_handle_button(ButtonId id, bool down);

AppInstallId watchface_get_default_install_id(void);

void watchface_launch_default(const CompositorTransition *animation);

void watchface_set_timeline_peek_enabled(bool visible);

void watchface_reset_click_manager(void);
