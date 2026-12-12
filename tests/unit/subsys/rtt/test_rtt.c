/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/rtt/rtt.h>

#include <pbl_test.h>

void pbl_rtt_reset_for_test(void);

// Fakes
///////////////////////////////////////////////////////////

static uint32_t s_waited_us;
// The probe reads this many bytes of channel 0 each time the target waits
static size_t s_read_while_waiting;

void pbl_irq_lock(void) {
}

void pbl_irq_unlock(void) {
}

// What a probe does
static size_t prv_probe_read(unsigned int ch, char *buf, size_t max) {
  struct pbl_rtt_buffer *up = &_SEGGER_RTT.up[ch];
  size_t n = 0U;

  while (n < max && up->rd != up->wr) {
    buf[n++] = (char)up->buf[up->rd];
    up->rd = (up->rd + 1U) % up->size;
  }
  return n;
}

static void prv_probe_send(const char *data) {
  struct pbl_rtt_buffer *down = &_SEGGER_RTT.down[0];

  for (size_t i = 0; data[i] != '\0'; i++) {
    down->buf[down->wr] = (uint8_t)data[i];
    down->wr = (down->wr + 1U) % down->size;
  }
}

void pbl_busy_wait_us(uint32_t us) {
  char buf[8];

  s_waited_us += us;
  (void)prv_probe_read(0U, buf, s_read_while_waiting);
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST_SETUP(rtt) {
  pbl_rtt_reset_for_test();
  s_waited_us = 0U;
  s_read_while_waiting = 0U;
}

PBL_TEST(rtt, sets_up_a_control_block_a_probe_finds) {
  pbl_test_assert_str_eq(_SEGGER_RTT.id, "");

  pbl_rtt_init();

  pbl_test_assert_str_eq(_SEGGER_RTT.id, "SEGGER RTT");
  pbl_test_assert_eq(_SEGGER_RTT.max_up, 2);
  pbl_test_assert_eq(_SEGGER_RTT.max_down, 1);
  pbl_test_assert_str_eq(_SEGGER_RTT.up[0].name, "Terminal");
  pbl_test_assert_str_eq(_SEGGER_RTT.down[0].name, "Terminal");
  pbl_test_assert_eq(_SEGGER_RTT.up[1].size, 8);
  pbl_test_assert(_SEGGER_RTT.up[0].buf != _SEGGER_RTT.up[1].buf);
  pbl_test_assert_eq(_SEGGER_RTT.down[0].size, 8);
}

PBL_TEST(rtt, writes_set_the_block_up) {
  char out[8];

  pbl_test_assert_eq(pbl_rtt_write(1U, "ab", 2U), 2);

  pbl_test_assert_str_eq(_SEGGER_RTT.id, "SEGGER RTT");
  pbl_test_assert_eq(prv_probe_read(1U, out, sizeof(out)), 2);
  pbl_test_assert(memcmp(out, "ab", 2) == 0);
  pbl_test_assert_eq(prv_probe_read(0U, out, sizeof(out)), 0);
}

PBL_TEST(rtt, drops_a_write_that_does_not_fit_whole) {
  char out[8];

  // One slot stays empty
  pbl_test_assert_eq(pbl_rtt_write(0U, "abcde", 5U), 5);
  pbl_test_assert_eq(pbl_rtt_write(0U, "fgh", 3U), 0);
  pbl_test_assert_eq(pbl_rtt_write(0U, "fg", 2U), 2);
  pbl_test_assert_eq(pbl_rtt_write(0U, "h", 1U), 0);

  pbl_test_assert_eq(prv_probe_read(0U, out, sizeof(out)), 7);
  pbl_test_assert(memcmp(out, "abcdefg", 7) == 0);

  // Across the end of the buffer
  pbl_test_assert_eq(pbl_rtt_write(0U, "xyz", 3U), 3);
  pbl_test_assert_eq(prv_probe_read(0U, out, sizeof(out)), 3);
  pbl_test_assert(memcmp(out, "xyz", 3) == 0);
}

PBL_TEST(rtt, ignores_missing_channels) {
  char in[4];

  pbl_test_assert_eq(pbl_rtt_write(2U, "a", 1U), 0);
  pbl_test_assert_eq(pbl_rtt_read(1U, in, sizeof(in)), 0);
  pbl_test_assert(pbl_rtt_flush(2U, 1000U));
}

PBL_TEST(rtt, reads_what_the_probe_sent) {
  char in[8];

  pbl_test_assert_eq(pbl_rtt_read(0U, in, sizeof(in)), 0);

  prv_probe_send("hello");
  pbl_test_assert_eq(pbl_rtt_read(0U, in, 2U), 2);
  pbl_test_assert(memcmp(in, "he", 2) == 0);
  pbl_test_assert_eq(pbl_rtt_read(0U, in, sizeof(in)), 3);
  pbl_test_assert(memcmp(in, "llo", 3) == 0);
  pbl_test_assert_eq(pbl_rtt_read(0U, in, sizeof(in)), 0);
}

PBL_TEST(rtt, flush_waits_only_for_a_probe_seen_reading) {
  char out[8];

  // No probe has read: nothing to wait for
  pbl_test_assert_eq(pbl_rtt_write(0U, "a", 1U), 1);
  pbl_test_assert(!pbl_rtt_flush(0U, 1000U));
  pbl_test_assert_eq(s_waited_us, 0);

  // One that has read is waited for until it catches up
  (void)prv_probe_read(0U, out, sizeof(out));
  pbl_test_assert_eq(pbl_rtt_write(0U, "bcd", 3U), 3);
  s_read_while_waiting = 1U;
  pbl_test_assert(pbl_rtt_flush(0U, 1000U));
  pbl_test_assert_eq(s_waited_us, 300);

  // Empty: nothing to wait for
  s_waited_us = 0U;
  pbl_test_assert(pbl_rtt_flush(0U, 1000U));
  pbl_test_assert_eq(s_waited_us, 0);
}

PBL_TEST(rtt, flush_stops_waiting_for_a_probe_gone) {
  char out[8];

  pbl_test_assert_eq(pbl_rtt_write(0U, "a", 1U), 1);
  (void)prv_probe_read(0U, out, sizeof(out));

  // The probe stops reading: waited for once, up to the timeout
  pbl_test_assert_eq(pbl_rtt_write(0U, "b", 1U), 1);
  pbl_test_assert(!pbl_rtt_flush(0U, 1000U));
  pbl_test_assert_eq(s_waited_us, 1000);

  // Then gone
  s_waited_us = 0U;
  pbl_test_assert_eq(pbl_rtt_write(0U, "c", 1U), 1);
  pbl_test_assert(!pbl_rtt_flush(0U, 1000U));
  pbl_test_assert_eq(s_waited_us, 0);

  // Until it reads again
  (void)prv_probe_read(0U, out, sizeof(out));
  pbl_test_assert_eq(pbl_rtt_write(0U, "d", 1U), 1);
  s_read_while_waiting = 1U;
  pbl_test_assert(pbl_rtt_flush(0U, 1000U));
  pbl_test_assert_eq(s_waited_us, 100);
}
