/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// Device I/O included
#define arch_mb()  __asm volatile("fence iorw, iorw" ::: "memory")
#define arch_rmb() __asm volatile("fence ir, ir" ::: "memory")
#define arch_wmb() __asm volatile("fence ow, ow" ::: "memory")
