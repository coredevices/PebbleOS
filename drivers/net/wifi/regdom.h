/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#define PBL_WIFI__NUM_RANGES 10U

// What a domain says of a range: 0 if not allowed, else the power in dBm and whether nothing is
// sent before an access point was heard
#define PBL_WIFI__DOMAIN_POWER   0x7fU
#define PBL_WIFI__DOMAIN_PASSIVE 0x80U

struct pbl_wifi__range {
  uint16_t first_mhz;
  uint16_t last_mhz;
};

struct pbl_wifi__country {
  char code[2];
  uint8_t domain;
};

extern const struct pbl_wifi__range pbl_wifi__ranges[PBL_WIFI__NUM_RANGES];
extern const uint8_t pbl_wifi__domains[][PBL_WIFI__NUM_RANGES];
extern const struct pbl_wifi__country pbl_wifi__countries[];
extern const size_t pbl_wifi__num_countries;
