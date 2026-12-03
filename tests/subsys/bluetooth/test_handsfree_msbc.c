/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/handsfree/msbc_priv.h"

#include <stdint.h>
#include <string.h>

#include <clar.h>

#define FRAME_LEN PBL_BT_HANDSFREE_MSBC_FRAME_LEN
#define CODED_LEN 57U
#define SYNC      0xadU

/*
 * The codec: a frame is the sync word, a number, filling and a sum of them all. What it is
 * given is written down, a digit for the number of a frame and L for one to make up.
 */

static struct pbl_bt_handsfree_msbc s_msbc;
static char s_got[64];
static size_t s_got_len;

static uint8_t prv_sum(const uint8_t *coded) {
  uint8_t sum = 0x5aU;

  for (size_t i = 0U; i < CODED_LEN - 1U; i++) {
    sum ^= coded[i];
  }

  return sum;
}

static bool prv_frame(const uint8_t *coded, void *arg) {
  cl_assert(arg == &s_msbc);
  cl_assert(s_got_len < sizeof(s_got) - 1U);

  if (coded == nullptr) {
    s_got[s_got_len++] = 'L';
    return true;
  }

  if (coded[0] != SYNC || coded[CODED_LEN - 1U] != prv_sum(coded)) {
    return false;
  }

  s_got[s_got_len++] = (char)('0' + coded[1]);

  return true;
}

static void prv_make(uint8_t *frame, uint8_t number) {
  static const uint8_t counts[] = {0x08U, 0x38U, 0xc8U, 0xf8U};
  uint8_t *coded = &frame[PBL_BT_HANDSFREE_MSBC_HEADER_LEN];

  frame[0] = 0x01U;
  frame[1] = counts[number % 4U];
  coded[0] = SYNC;
  coded[1] = number;
  /* Nothing a frame could start with */
  for (size_t i = 2U; i < CODED_LEN - 1U; i++) {
    coded[i] = (uint8_t)(0x40U + (number * 7U + i) % 32U);
  }
  coded[CODED_LEN - 1U] = prv_sum(coded);
  frame[FRAME_LEN - 1U] = 0U;
}

/*
 * A stream, a letter for each piece of it:
 *   F  a frame
 *   z  as many zeros as a frame is long
 *   d  a frame a byte of which, in the middle, went missing
 *   h  a frame with what looks like the start of one two thirds in
 *   b  a frame whose header does not count as it should
 *   x  a stray byte, the first of a header
 *   g  five bytes of nothing
 * Frames are numbered as they come, the damaged ones too.
 */
static size_t prv_stream(const char *pieces, uint8_t *stream) {
  uint8_t frame[FRAME_LEN];
  uint8_t number = 0U;
  size_t len = 0U;

  for (const char *piece = pieces; *piece != '\0'; piece++) {
    switch (*piece) {
      case 'F':
        prv_make(&stream[len], number++);
        len += FRAME_LEN;
        break;
      case 'z':
        memset(&stream[len], 0, FRAME_LEN);
        len += FRAME_LEN;
        break;
      case 'd':
        prv_make(frame, number++);
        memcpy(&stream[len], frame, 30U);
        memcpy(&stream[len + 30U], &frame[31], FRAME_LEN - 31U);
        len += FRAME_LEN - 1U;
        break;
      case 'h':
        prv_make(frame, number++);
        frame[40] = 0x01U;
        frame[41] = 0x38U;
        frame[42] = SYNC;
        frame[FRAME_LEN - 2U] = prv_sum(&frame[PBL_BT_HANDSFREE_MSBC_HEADER_LEN]);
        memcpy(&stream[len], frame, FRAME_LEN);
        len += FRAME_LEN;
        break;
      case 'b':
        prv_make(&stream[len], number++);
        stream[len + 1U] = 0x18U;
        len += FRAME_LEN;
        break;
      case 'x':
        stream[len++] = 0x01U;
        break;
      case 'g':
        memset(&stream[len], 0x55, 5U);
        len += 5U;
        break;
      default:
        cl_fail("Unknown piece");
        break;
    }
  }

  return len;
}

struct stream {
  const char *pieces;
  /* Length of the packets the stream comes in */
  size_t packet;
  /* A packet that did not come well, if not negative */
  int lost;
  const char *expected;
};

static const struct stream s_streams[] = {
  /* Frames one to a packet, and across packets of other lengths */
  {"FFFF", 60U, -1, "0123"},
  {"FFFF", 24U, -1, "0123"},
  {"FFFF", 30U, -1, "0123"},
  {"FFFF", 48U, -1, "0123"},
  {"FFFF", 1U, -1, "0123"},
  /* A packet lost takes the frames it had part of with it, and their time is made up */
  {"FFFF", 60U, 1, "0L23"},
  {"FFFFF", 24U, 3, "0L234"},
  {"FFFF", 30U, 3, "0L23"},
  {"FFFF", 48U, 1, "LL23"},
  /* Nothing sent yet: its time goes by all the same */
  {"zzFF", 60U, -1, "LL01"},
  {"zzzFF", 24U, -1, "LLL01"},
  /* A byte less: the frame is lost, the next ones are found, and a byte of time is owed */
  {"FdFF", 60U, -1, "023"},
  {"FdFFgggggggggggg", 60U, -1, "023L"},
  /* A header that was no header, seen once the start of its frame was lost */
  {"FhFF", 30U, 2, "0L23"},
  /* Read in step, it is not looked at */
  {"FhFF", 30U, -1, "0123"},
  /* The byte that is not what a header goes on with may start one */
  {"xFF", 60U, -1, "01"},
  {"FxxFF", 60U, -1, "012"},
  /* A header has to count as headers do */
  {"FbF", 60U, -1, "0L2"},
  /* Noise between frames */
  {"gFgF", 60U, -1, "01"},
};

void test_handsfree_msbc__initialize(void) {
  pbl_bt_handsfree__msbc_init(&s_msbc, prv_frame, &s_msbc);
  memset(s_got, 0, sizeof(s_got));
  s_got_len = 0U;
}

void test_handsfree_msbc__cleanup(void) {
}

void test_handsfree_msbc__finds_the_frames(void) {
  uint8_t stream[20U * FRAME_LEN];

  for (size_t i = 0U; i < sizeof(s_streams) / sizeof(s_streams[0]); i++) {
    const struct stream *s = &s_streams[i];
    const size_t len = prv_stream(s->pieces, stream);

    test_handsfree_msbc__initialize();
    for (size_t at = 0U, packet = 0U; at < len; at += s->packet, packet++) {
      const size_t count = len - at < s->packet ? len - at : s->packet;

      pbl_bt_handsfree__msbc_rx(&s_msbc, &stream[at], count, (int)packet != s->lost);
    }

    cl_assert_equal_s(s_got, s->expected);
  }
}

/* A frame is given out, found or made up, for every frame length of data, whatever comes */
void test_handsfree_msbc__keeps_the_time(void) {
  uint8_t stream[20U * FRAME_LEN];
  uint32_t seed = 1U;
  const size_t len = prv_stream("FFFFFFFFFFFFFFFFFFFF", stream);

  for (unsigned int round = 0U; round < 200U; round++) {
    size_t given = 0U;

    test_handsfree_msbc__initialize();
    for (size_t at = 0U; at < len;) {
      size_t count;

      seed = seed * 1664525U + 1013904223U;
      count = 1U + (seed >> 8) % 70U;
      count = len - at < count ? len - at : count;
      /* One packet in eight is lost, and one in eight starts a byte late */
      if ((seed >> 16) % 8U == 0U) {
        pbl_bt_handsfree__msbc_rx(&s_msbc, &stream[at], count, false);
        given += count;
      } else if ((seed >> 20) % 8U == 0U && count > 1U) {
        pbl_bt_handsfree__msbc_rx(&s_msbc, &stream[at + 1U], count - 1U, true);
        given += count - 1U;
      } else {
        pbl_bt_handsfree__msbc_rx(&s_msbc, &stream[at], count, true);
        given += count;
      }
      at += count;

      cl_assert_equal_i(s_got_len, (given - s_msbc.len - s_msbc.lost) / FRAME_LEN);
      cl_assert_equal_i((given - s_msbc.len - s_msbc.lost) % FRAME_LEN, 0);
      cl_assert(s_msbc.lost < FRAME_LEN);
      s_got_len = 0U;
      given = s_msbc.len + s_msbc.lost;
    }
  }
}

void test_handsfree_msbc__headers_count(void) {
  static const uint8_t counts[] = {0x08U, 0x38U, 0xc8U, 0xf8U, 0x08U};
  uint8_t frame[FRAME_LEN];

  for (size_t i = 0U; i < sizeof(counts); i++) {
    pbl_bt_handsfree__msbc_header(&s_msbc, frame);
    cl_assert_equal_i(frame[0], 0x01);
    cl_assert_equal_i(frame[1], counts[i]);
  }
}
