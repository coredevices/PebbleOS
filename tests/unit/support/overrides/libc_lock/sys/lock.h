/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// The lock type of newlib's retargetable locking, which host C libraries lack.
struct __lock;
typedef struct __lock *_LOCK_T;
