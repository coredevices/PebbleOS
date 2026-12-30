/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

//! @file
//!
//! Boring test app that vibes 5 times and quits

#include <pebble/process_management/pebble_process_md.h>

const PebbleProcessMd *mfg_vibration_app_get_info(void);
