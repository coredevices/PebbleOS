/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

// Keep LPSYS awake so that its registers can be accessed. Reference counted.
void soc_sf32lb_lpsys_wake(void);

void soc_sf32lb_lpsys_release(void);

// Reset the LCPU and the Bluetooth MAC, and hold the LCPU. LPSYS must be awake. No effect if the
// LCPU is held already.
void soc_sf32lb_lpsys_halt(void);
