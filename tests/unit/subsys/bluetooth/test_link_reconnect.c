/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bluetooth/link/reconnect.h"

#include <clar.h>

static struct reconnect s_reconnect;

static void prv_page(void) {
  cl_assert_equal_i(pbl_bt_link__reconnect_timeout(&s_reconnect, false, false), RECONNECT_PAGE);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_PAGING);
}

/* The service was up, and the link is lost. */
static void prv_lose(void) {
  s_reconnect = (struct reconnect){0};
  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_LOST), 5000);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_WAITING);
}

void test_link_reconnect__initialize(void) {
  s_reconnect = (struct reconnect){0};
}

void test_link_reconnect__cleanup(void) {
}

void test_link_reconnect__start_pages_at_once_then_a_few_times(void) {
  pbl_bt_link__reconnect_begin(&s_reconnect);
  prv_page();

  for (unsigned int i = 0U; i < RECONNECT_ATTEMPTS; i++) {
    cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), 5000);
    cl_assert_equal_i(s_reconnect.state, RECONNECT_WAITING);
    prv_page();
  }

  cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
}

void test_link_reconnect__over_once_the_service_is_up(void) {
  pbl_bt_link__reconnect_begin(&s_reconnect);
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_AWAITING_SERVICE);
  pbl_bt_link__reconnect_end(&s_reconnect);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);

  /* Nothing left to fail, and a link the device ends itself starts nothing */
  cl_assert_equal_i(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
}

void test_link_reconnect__lost_link_backs_off(void) {
  static const uint32_t delays[RECONNECT_LOST_ATTEMPTS] = {
    5000U, 10000U, 20000U, 40000U, 60000U, 60000U, 60000U, 60000U, 60000U, 60000U, 60000U, 60000U,
  };

  prv_lose();
  prv_page();
  for (unsigned int i = 0U; i < RECONNECT_LOST_ATTEMPTS; i++) {
    cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), delays[i]);
    prv_page();
  }

  cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
}

void test_link_reconnect__service_fails_then_the_peer_drops_the_link(void) {
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);

  /* One attempt gone, whichever of the two comes first */
  cl_assert_equal_i(pbl_bt_link__reconnect_service_failed(&s_reconnect), 5000);
  cl_assert_equal_i(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  cl_assert_equal_i(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_WAITING);
  prv_page();
}

void test_link_reconnect__the_peer_drops_the_link_then_service_fails(void) {
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);

  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 5000);
  cl_assert_equal_i(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  cl_assert_equal_i(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_WAITING);
  prv_page();

  /* Also when it comes after the next page started */
  cl_assert_equal_i(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_PAGING);
}

void test_link_reconnect__a_link_that_comes_up_does_not_give_attempts_back(void) {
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

  cl_assert_equal_i(rounds, RECONNECT_LOST_ATTEMPTS + 1U);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
}

void test_link_reconnect__a_link_that_stays_gets_its_service_asked_again(void) {
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  cl_assert_equal_i(pbl_bt_link__reconnect_service_failed(&s_reconnect), 5000);

  cl_assert_equal_i(pbl_bt_link__reconnect_timeout(&s_reconnect, true, false),
                    RECONNECT_CONNECT_SERVICE);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_AWAITING_SERVICE);
  cl_assert_equal_i(pbl_bt_link__reconnect_service_failed(&s_reconnect), 10000);
}

void test_link_reconnect__the_peer_connects_by_itself_meanwhile(void) {
  prv_lose();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_AWAITING_SERVICE);

  /* It had the wait that was due to bring its service: it is connected for it */
  cl_assert_equal_i(pbl_bt_link__reconnect_timeout(&s_reconnect, true, false),
                    RECONNECT_CONNECT_SERVICE);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_AWAITING_SERVICE);
  pbl_bt_link__reconnect_end(&s_reconnect);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
  cl_assert_equal_i(pbl_bt_link__reconnect_timeout(&s_reconnect, true, true), RECONNECT_NOTHING);

  /* Nor does one that finds the service up */
  prv_lose();
  cl_assert_equal_i(pbl_bt_link__reconnect_timeout(&s_reconnect, true, true), RECONNECT_NOTHING);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
}

void test_link_reconnect__the_application_stops_it(void) {
  prv_lose();
  pbl_bt_link__reconnect_end(&s_reconnect);
  cl_assert_equal_i(pbl_bt_link__reconnect_timeout(&s_reconnect, false, false), RECONNECT_NOTHING);

  /* The link it then ends itself starts nothing */
  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);

  /* Nor does a page that was under way */
  prv_lose();
  prv_page();
  pbl_bt_link__reconnect_end(&s_reconnect);
  cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
}

void test_link_reconnect__the_application_pages(void) {
  /* By itself: one attempt */
  pbl_bt_link__reconnect_paging(&s_reconnect);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_PAGING);
  cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), 0);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);

  /* During a sequence: it goes on if that fails, and the wait that was due does nothing */
  prv_lose();
  pbl_bt_link__reconnect_paging(&s_reconnect);
  cl_assert_equal_i(pbl_bt_link__reconnect_timeout(&s_reconnect, false, false), RECONNECT_NOTHING);
  cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), 5000);
  cl_assert_equal_i(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 1U);
}

void test_link_reconnect__a_peer_that_ends_the_link_is_paged_later(void) {
  static const uint32_t delays[] = {10000U, 20000U, 40000U, 60000U};

  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_ENDED), 10000);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_WAITING);
  cl_assert_equal_i(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS);

  for (unsigned int i = 0U; i < sizeof(delays) / sizeof(delays[0]); i++) {
    prv_page();
    cl_assert_equal_i(pbl_bt_link__reconnect_page_failed(&s_reconnect), delays[i]);
  }

  /* It ends the link again before its service is up: one more attempt of the same sequence */
  prv_page();
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_ENDED), 60000);
  cl_assert_equal_i(s_reconnect.attempts, RECONNECT_LOST_ATTEMPTS - 5U);
}

void test_link_reconnect__a_peer_that_comes_and_goes_starts_nothing(void) {
  pbl_bt_link__reconnect_link_up(&s_reconnect);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
  cl_assert_equal_i(pbl_bt_link__reconnect_service_failed(&s_reconnect), 0);
  cl_assert_equal_i(pbl_bt_link__reconnect_link_down(&s_reconnect, RECONNECT_CAUSE_OTHER), 0);
  cl_assert_equal_i(s_reconnect.state, RECONNECT_IDLE);
}
