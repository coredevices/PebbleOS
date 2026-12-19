/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "canopen_internal.h"

static bool prv_is_dummy(uint16_t index) {
  return index >= PBL_CANOPEN_TYPE_BOOLEAN && index <= PBL_CANOPEN_TYPE_UNSIGNED32;
}

static uint8_t prv_dummy_size(uint16_t index) {
  static const uint8_t sizes[] = {1U, 1U, 2U, 4U, 1U, 2U, 4U};

  return sizes[index - 1U];
}

uint32_t pbl_canopen__pdo_map(struct pbl_canopen *co, uint16_t map_index, bool tx, uint8_t count,
                              size_t max_len, const struct pbl_canopen_od_entry **map,
                              uint8_t *map_len, size_t *len) {
  const struct pbl_canopen_od *od = co->cfg.od;
  uint8_t attr = tx ? PBL_CANOPEN_ATTR_TPDO : PBL_CANOPEN_ATTR_RPDO;
  size_t total = 0U;

  for (uint8_t i = 0U; i < count; i++) {
    uint32_t m = pbl_canopen__od_get_u32(od, map_index, i + 1U);
    uint16_t index = (uint16_t)(m >> 16);
    uint8_t subindex = (uint8_t)(m >> 8);
    uint8_t bits = (uint8_t)m;
    const struct pbl_canopen_od_entry *e = nullptr;
    uint8_t n;

    if (bits == 0U || (bits % 8U) != 0U) {
      return PBL_CANOPEN__ABORT_NO_MAP;
    }
    n = bits / 8U;

    if (!tx && prv_is_dummy(index)) {
      if (prv_dummy_size(index) != n) {
        return PBL_CANOPEN__ABORT_NO_MAP;
      }
    } else {
      e = pbl_canopen__od_find(od, index, subindex);
      if (e == nullptr) {
        return PBL_CANOPEN__ABORT_NO_OBJECT;
      }
      if ((e->attr & attr) == 0U || e->size != n) {
        return PBL_CANOPEN__ABORT_NO_MAP;
      }
    }

    total += n;
    if (total > max_len) {
      return PBL_CANOPEN__ABORT_MAP_LEN;
    }

    if (map != nullptr) {
      map[i] = e;
      map_len[i] = n;
    }
  }

  *len = total;

  return 0U;
}
