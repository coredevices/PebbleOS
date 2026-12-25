/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SERVICE_BLUETOOTH_HANDSFREE
#include "favorites.h"

#include <string.h>

bool call_number_valid(const char *number) {
  if (*number == '+') {
    number++;
  }
  const size_t digits = strspn(number, "0123456789");
  return digits && digits <= 15 && !number[digits];
}

void call_favorites_add(CallFavorites *list, const char *name, size_t name_len, const char *address,
                        size_t len, uint8_t order) {
  // Break ties in sync order. Older Chat records have no explicit order.
  CallFavorite entry = {.rank = ((uint32_t)order << 24) | ++list->sequence};
  size_t n = 0;
  for (size_t i = 0; i < len; ++i) {
    char c = address[i];
    if (c && strchr(" ()-.", c)) {
      continue;
    }
    // Reject extensions, service codes and long numbers. Never dial a prefix.
    if (!c || n == sizeof(entry.number) - 1) {
      return;
    }
    entry.number[n++] = c;
  }
  if (!call_number_valid(entry.number)) {
    return;
  }
  // The first synced occurrence wins, even if it falls outside the requested page.
  // Prefix the digits to preserve leading zeros and distinguish international numbers.
  const bool international = entry.number[0] == '+';
  uint64_t key = international ? 2 : 1;
  for (size_t i = international; i < n; ++i) {
    key = key * 10 + (entry.number[i] - '0');
  }
  for (unsigned i = 0; i < list->seen_count; ++i) {
    if (list->seen[i] == key) {
      return;
    }
  }
  if (list->seen_count < sizeof(list->seen) / sizeof(list->seen[0])) {
    list->seen[list->seen_count++] = key;
  }
  if (list->backwards ? entry.rank >= list->cursor : entry.rank <= list->cursor) {
    return;
  }

  if (name_len >= sizeof(entry.name)) {
    name_len = sizeof(entry.name) - 1;
    while (name_len && (name[name_len] & 0xc0) == 0x80) {
      name_len--;
    }
  }
  if (name_len) {
    memcpy(entry.name, name, name_len);
  }

  unsigned pos = 0;
  for (unsigned i = 0; i < list->count; ++i) {
    pos += list->items[i].rank < entry.rank;
  }
  if (list->count < sizeof(list->items) / sizeof(list->items[0])) {
    list->count++;
  } else {
    list->more = true;
    if (list->backwards) {
      if (!pos) {
        return;
      }
      memmove(list->items, list->items + 1, (list->count - 1) * sizeof(entry));
      pos--;
    }
  }
  if (pos < list->count) {
    memmove(&list->items[pos + 1], &list->items[pos], (list->count - pos - 1) * sizeof(entry));
    list->items[pos] = entry;
  }
}
#endif
