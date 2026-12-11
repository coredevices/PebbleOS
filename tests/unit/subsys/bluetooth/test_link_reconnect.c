/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/link/reconnect.h"

#include <pbl_test.h>

static struct reconnect s_reconnect;

static void prv_page(void) {
  pbl_test_assert_eq(pbl_bt_link__reconnect_timeout(&s_reconnect, false, false), RECONNECT_PAGE);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_PAGING);
}

/* The service was up, and the link is lost. */
static void prv_lose(void) {
  s_reconnect = (struct reconnect){0};
  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_LOST), 5000);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_WAITING);
}

PBL_TEST_SETUP(link_reconnect) {
  s_reconnect = (struct reconnect){0};
}

PBL_TEST_TEARDOWN(link_reconnect) {
}

PBL_TEST(link_reconnect, start_pages_at_once_then_a_few_times) {
  pbl_bt_link__reconnect_begin(&s_reconnect);
  prv_page();

  for (unsigned int i = 0U; i < RECONNECT_ATTEMPTS; i++) {
    pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), 5000);
    pbl_test_assert_eq(s_reconnect.state, RECONNECT_WAITING);
    prv_page();
  }

  pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
}

PBL_TEST(link_reconnect, over_once_the_service_is_up) {
  pbl_bt_link__reconnect_begin(&s_reconnect);
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_AWAITING_SERVICE);
  pbl_bt_link__reconnect_end(&s_reconnect);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);

  /* Nothing left to fail, and a link the device ends itself starts nothing */
  pbl_test_assert_eq(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
}

PBL_TEST(link_reconnect, lost_link_backs_off) {
  static const uint32_t delays[RECONNECT_LOST_ATTEMPTS] = {
    5000U, 10000U, 20000U, 40000U, 60000U, 60000U, 60000U, 60000U, 60000U, 60000U, 60000U, 60000U,
  };

  prv_lose();
  prv_page();
  for (unsigned int i = 0U; i < RECONNECT_LOST_ATTEMPTS; i++) {
    pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), delays[i]);
    prv_page();
  }

  pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
}

PBL_TEST(link_reconnect, service_fails_then_the_peer_drops_the_link) {
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);

  /* One attempt gone, whichever of the two comes first */
  pbl_test_assert_eq(pbl_bt_link__reconnect_service_failed(&s_reconnect), 5000);
  pbl_test_assert_eq(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  pbl_test_assert_eq(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_WAITING);
  prv_page();
}

PBL_TEST(link_reconnect, the_peer_drops_the_link_then_service_fails) {
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);

  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 5000);
  pbl_test_assert_eq(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  pbl_test_assert_eq(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_WAITING);
  prv_page();

  /* Also when it comes after the next page started */
  pbl_test_assert_eq(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_PAGING);
}

PBL_TEST(link_reconnect, a_link_that_comes_up_does_not_give_attempts_back) {
  uint32_t delay;
  unsigned int rounds = 0U;

  prv_lose();
  do {
    prv_page();
    pbl_bt_link__reconnect_link_up(&s_reconnect);
    /* Lost again before the service: not a new sequence */
    delay = pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_LOST);
    rounds++;
  } while (delay != 0U);

  pbl_test_assert_eq(rounds, RECONNECT_LOST_ATTEMPTS + 1U);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
}

PBL_TEST(link_reconnect, a_link_that_stays_gets_its_service_asked_again) {
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  pbl_test_assert_eq(pbl_bt_link__reconnect_service_failed(&s_reconnect), 5000);

  pbl_test_assert_eq(pbl_bt_link__reconnect_timeout(&s_reconnect, true, false),
                     RECONNECT_CONNECT_SERVICE);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_AWAITING_SERVICE);
  pbl_test_assert_eq(pbl_bt_link__reconnect_service_failed(&s_reconnect), 10000);
}

PBL_TEST(link_reconnect, the_peer_connects_by_itself_meanwhile) {
  prv_lose();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_AWAITING_SERVICE);

  /* It had the wait that was due to bring its service: it is connected for it */
  pbl_test_assert_eq(pbl_bt_link__reconnect_timeout(&s_reconnect, true, false),
                     RECONNECT_CONNECT_SERVICE);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_AWAITING_SERVICE);
  pbl_bt_link__reconnect_end(&s_reconnect);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
  pbl_test_assert_eq(pbl_bt_link__reconnect_timeout(&s_reconnect, true, true), RECONNECT_NOTHING);

  /* Nor does one that finds the service up */
  prv_lose();
  pbl_test_assert_eq(pbl_bt_link__reconnect_timeout(&s_reconnect, true, true), RECONNECT_NOTHING);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
}

PBL_TEST(link_reconnect, the_application_stops_it) {
  prv_lose();
  pbl_bt_link__reconnect_end(&s_reconnect);
  pbl_test_assert_eq(pbl_bt_link__reconnect_timeout(&s_reconnect, false, false), RECONNECT_NOTHING);

  /* The link it then ends itself starts nothing */
  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);

  /* Nor does a page that was under way */
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_end(&s_reconnect);
  pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
}

PBL_TEST(link_reconnect, the_application_pages) {
  /* By itself: one attempt */
  pbl_bt_link__reconnect_paging(&s_reconnect);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_PAGING);
  pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);

  /* During a sequence: it goes on if that fails, and the wait that was due does nothing */
  prv_lose();
  pbl_bt_link__reconnect_paging(&s_reconnect);
  pbl_test_assert_eq(pbl_bt_link__reconnect_timeout(&s_reconnect, false, false), RECONNECT_NOTHING);
  pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), 5000);
  pbl_test_assert_eq(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
}

PBL_TEST(link_reconnect, a_peer_that_ends_the_link_is_paged_later) {
  static const uint32_t delays[] = {10000U, 20000U, 40000U, 60000U};

  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_ENDED), 10000);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_WAITING);
  pbl_test_assert_eq(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS);

  for (unsigned int i = 0U; i < sizeof(delays) / sizeof(delays[0]); i++) {
    prv_page();
    pbl_test_assert_eq(pbl_bt_link__reconnect_page_failed(&s_reconnect), delays[i]);
  }

  /* It ends the link again before its service is up: one more attempt of the same sequence */
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_ENDED), 60000);
  pbl_test_assert_eq(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 5U);
}

PBL_TEST(link_reconnect, a_peer_that_comes_and_goes_starts_nothing) {
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
  pbl_test_assert_eq(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  pbl_test_assert_eq(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  pbl_test_assert_eq(s_reconnect.state, RECONNECT_IDLE);
}
