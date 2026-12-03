/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "msbc_priv.h"

#include <string.h>

#include <pbl/util/size.h>

#define FRAME_LEN PBL_BT_HANDSFREE_MSBC_FRAME_LEN
/* What a frame starts with: two bytes of header, then the sync word of the codec */
#define HEADER     0x01U
#define SYNC       0xadU
#define PREFIX_LEN 3U

/* The second byte of the header counts the frames, two bits written twice over */
static const uint8_t s_counts[] = {0x08U, 0x38U, 0xc8U, 0xf8U};

static bool prv_is_count(uint8_t byte) {
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_counts); i++) {
    if (byte == s_counts[i]) {
      return true;
    }
  }

  return false;
}

/* Whether a frame may start with these bytes, as far as they go */
static bool prv_may_start(const uint8_t *data, size_t len) {
  if (len >= 1U && data[0] != HEADER) {
    return false;
  }
  if (len >= 2U && !prv_is_count(data[1])) {
    return false;
  }
  if (len >= PREFIX_LEN && data[2] != SYNC) {
    return false;
  }

  return true;
}

/* Bytes went by out of a frame: a frame is made up for every frame length of them */
static void prv_lost(struct pbl_bt_handsfree_msbc *msbc, size_t len) {
  msbc->lost += len;
  while (msbc->lost >= FRAME_LEN) {
    msbc->lost -= FRAME_LEN;
    (void)msbc->fn(nullptr, msbc->arg);
  }
}

/* Drops what is kept up to the next byte a frame may start with, the first one aside */
static void prv_resync(struct pbl_bt_handsfree_msbc *msbc) {
  size_t skip = 1U;

  while (skip < msbc->len && !prv_may_start(&msbc->frame[skip], msbc->len - skip)) {
    skip++;
  }

  msbc->len -= skip;
  memmove(msbc->frame, &msbc->frame[skip], msbc->len);
  prv_lost(msbc, skip);
}

void pbl_bt_handsfree__msbc_init(struct pbl_bt_handsfree_msbc *msbc,
                                 pbl_bt_handsfree__msbc_frame_fn *fn, void *arg) {
  *msbc = (struct pbl_bt_handsfree_msbc){.fn = fn, .arg = arg};
}

void pbl_bt_handsfree__msbc_rx(struct pbl_bt_handsfree_msbc *msbc, const uint8_t *data, size_t len,
                               bool good) {
  if (!good) {
    /* Whatever frame this was part of is lost with it */
    const size_t kept = msbc->len;

    msbc->len = 0U;
    prv_lost(msbc, kept + len);
    return;
  }

  for (size_t i = 0U; i < len; i++) {
    msbc->frame[msbc->len++] = data[i];

    if (msbc->len <= PREFIX_LEN) {
      if (!prv_may_start(msbc->frame, msbc->len)) {
        prv_resync(msbc);
      }
      continue;
    }

    if (msbc->len < FRAME_LEN) {
      continue;
    }

    if (msbc->fn(&msbc->frame[PBL_BT_HANDSFREE_MSBC_HEADER_LEN], msbc->arg)) {
      msbc->len = 0U;
    } else {
      /* Not a frame after all: one may start anywhere in it */
      prv_resync(msbc);
    }
  }
}

void pbl_bt_handsfree__msbc_header(struct pbl_bt_handsfree_msbc *msbc, uint8_t *frame) {
  frame[0] = HEADER;
  frame[1] = s_counts[msbc->count++ % PBL_ARRAY_SIZE(s_counts)];
}
