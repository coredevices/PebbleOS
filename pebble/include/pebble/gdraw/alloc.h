/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file gdraw/alloc.h
//! Where GDraw allocates its objects and scratch buffers, which the application provides.

#pragma once

#include <stddef.h>

//! Allocate @p size bytes, NULL if they are not available.
void *gdraw_malloc(size_t size);

//! Allocate @p size bytes set to zero, NULL if they are not available.
void *gdraw_zalloc(size_t size);

//! Free memory the library owns: what it allocated, or what it was given to free.
void gdraw_free(void *ptr);
