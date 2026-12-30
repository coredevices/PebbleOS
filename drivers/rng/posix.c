/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stddef.h>

#include <pbl/drivers/rng/driver.h>
#include <pbl/drivers/rng/posix.h>

#include <sys/random.h>

static int prv_read_word(const struct pbl_rng *rng, uint32_t *word) {
  if (getentropy(word, sizeof(*word)) != 0) {
    return -errno;
  }

  return 0;
}

static const struct pbl_rng_ops s_ops = {
  .read_word = prv_read_word,
};

PBL_RNG_STATE_DEFINE(pbl_rng_posix);
const struct pbl_rng pbl_rng_posix = PBL_RNG_INIT(pbl_rng_posix, "rng", nullptr, &s_ops);
PBL_DEVICE_REGISTER(pbl_rng_posix, &pbl_rng_posix.dev);
