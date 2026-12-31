/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <FreeInkMenus.h>

typedef struct {
  uint32_t entries;
  uint32_t strings;
  uint32_t id;
} FreeInkLocale;

extern const FreeInkLocale freeink_catalog__locales[FI_MENU_COUNT];

// Supply a physical system-resource read. The catalog adapter never owns memory.
int freeink_catalog__read_resource(uint32_t offset, void *bytes, size_t count);
int freeink_catalog__read(void *data, uint32_t offset, void *bytes, size_t count);
