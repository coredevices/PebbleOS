/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

//! Parks the app briefly when the background system work queue starves, from its watchdog.
//! @return 0, or the error adding the watchdog of the queue.
int app_throttle_init(void);
