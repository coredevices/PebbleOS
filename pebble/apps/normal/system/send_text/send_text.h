/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/uuid.h>

#include <pebble/graphics/ui/window.h>
#include <pebble/process_management/pebble_process_md.h>

const PebbleProcessMd *send_text_app_get_info();

//! A null callback selects the standalone Send Text flow.
typedef void (*SendTextContactSelected)(const Uuid *contact, const char *name, void *context);
Window *send_text_open_contacts(bool animated, SendTextContactSelected selected, void *context);
void send_text_close_contacts(Window *window);
