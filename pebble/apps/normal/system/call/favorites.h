/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// E.164, optional leading plus and terminator.
typedef struct {
  char number[17];
  char name[48];
  uint32_t rank;
} CallFavorite;

typedef struct {
  CallFavorite items[20];
  // Legacy Chat has an 8-bit contact count. Keep only compact keys outside the page.
  uint64_t seen[UINT8_MAX + 1];
  unsigned seen_count;
  unsigned count;
  unsigned sequence;
  uint32_t cursor;
  bool backwards;
  bool more;
} CallFavorites;

bool call_number_valid(const char *number);
void call_favorites_add(CallFavorites *list, const char *name, size_t name_len, const char *address,
                        size_t len, uint8_t order);
