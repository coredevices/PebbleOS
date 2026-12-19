/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/drivers/rng.h>
#include <pbl/kernel/assert.h>

#include <trng/trng.h>

struct trng_dev {
  uint8_t unused;
};

static struct trng_dev s_trng;

void *os_dev_open(const char *devname, uint32_t timo, void *arg) {
  PBL_ASSERTN(strcmp(devname, "trng") == 0);

  return &s_trng;
}

size_t trng_read(struct trng_dev *trng, void *ptr, size_t size) {
  PBL_ASSERTN(pbl_rng_read(RNG, ptr, size) == 0);

  return size;
}
