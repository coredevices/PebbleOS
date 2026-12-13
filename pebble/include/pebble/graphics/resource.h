/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/resource.h
//! Data the application keeps as resources, which the subsystem reads through it. A store is a
//! set of resources, as those of the running app.

#pragma once

#include <stddef.h>
#include <stdint.h>

//! The store of the running app.
uint32_t graphics_resource_get_app_store(void);

//! The size of resource @p id in @p store, 0 if there is none.
size_t graphics_resource_size(uint32_t store, uint32_t id);

//! Reads up to @p size bytes at @p offset of resource @p id in @p store into @p buf.
//! @return The number of bytes read
size_t graphics_resource_read(uint32_t store, uint32_t id, size_t offset, void *buf, size_t size);
