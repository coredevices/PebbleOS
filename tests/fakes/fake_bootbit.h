/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

#include <pebble/boot/bootbit.h>

uint32_t fake_bootbit_get(void);
void fake_bootbit_reset(void);
