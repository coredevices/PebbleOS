/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

//! @file graphics/resource.h
//! Data the application keeps as resources, which the subsystem reads through it. A store is a
//! set of resources, as those of the running app.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! The store of the running app.
uint32_t graphics_resource_get_app_store(void);

//! The store of the system's resources.
uint32_t graphics_resource_get_system_store(void);

//! Whether resource @p id exists in @p store.
bool graphics_resource_is_valid(uint32_t store, uint32_t id);

//! Makes resource @p id of @p store ready to be read for as long as it is used.
//! @return Whether it can be read
bool graphics_resource_prepare(uint32_t store, uint32_t id);

//! The size of resource @p id in @p store, 0 if there is none.
size_t graphics_resource_size(uint32_t store, uint32_t id);

//! Reads up to @p size bytes at @p offset of resource @p id in @p store into @p buf.
//! @return The number of bytes read
size_t graphics_resource_read(uint32_t store, uint32_t id, size_t offset, void *buf, size_t size);
