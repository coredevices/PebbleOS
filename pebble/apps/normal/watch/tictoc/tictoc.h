/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/process_management/pebble_process_md.h>

void tictoc_main(void);

const PebbleProcessMd *tictoc_get_app_info(void);
