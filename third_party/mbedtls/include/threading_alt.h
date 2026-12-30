/*
 * SPDX-FileCopyrightText: 2026 Core Devices LLC
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <pbl/kernel/mutex.h>

typedef struct {
  struct pbl_mutex m;
} mbedtls_threading_mutex_t;
