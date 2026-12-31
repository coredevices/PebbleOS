/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdint.h>

#include <pebble/applib/moddable/moddable.h>

//! Creates and runs the XS machine of the current app until it exits.
//! @param cr Configuration record, or NULL for default settings.
//! @param record_size Bytes of @p cr that are valid.
void moddable_create_machine(const ModdableCreationRecord *cr, uint32_t record_size);

//! Releases what the last app left open in the kernel. Call on Main, once the app is gone.
void moddable_app_cleanup(void);
