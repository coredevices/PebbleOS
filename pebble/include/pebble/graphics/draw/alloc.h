/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/alloc.h
//! Where the drawing code allocates its objects and scratch buffers, which the application
//! provides.

#pragma once

#include <stddef.h>

//! Allocate @p size bytes, NULL if they are not available.
void *graphics_malloc(size_t size);

//! Allocate @p size bytes set to zero, NULL if they are not available.
void *graphics_zalloc(size_t size);

//! Free memory the library owns: what it allocated, or what it was given to free.
void graphics_free(void *ptr);

//! Called when an allocation the library cannot do without fails, for the application to handle
//! running out of memory. Does not return.
[[noreturn]] void graphics_alloc_failed(size_t size);
