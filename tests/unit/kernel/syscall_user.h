/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

// From the arch's syscall header, which host builds don't include.
uintptr_t arch_syscall_caller_sp(void);
