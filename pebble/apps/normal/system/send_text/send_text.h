/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/process_management/pebble_process_md.h>

const PebbleProcessMd *send_text_app_get_info();

//! Pushes the contact list over the running app (the chat UI's Send Message).
void send_text_push_contact_picker(void);
