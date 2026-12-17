/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/process_management/pebble_process_md.h>

const PebbleProcessMd *mfg_accel_app_get_info(void);

#ifdef CONFIG_SENSOR_MAG
const PebbleProcessMd *mfg_mag_app_get_info(void);
#endif
