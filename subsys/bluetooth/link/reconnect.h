/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>

/*
 * Getting back to a peer: a sequence of attempts, which is only over once the service that
 * gates it is connected, or once it has no attempts left. Whatever fails before that, the page,
 * the service or the link again, is tried again after a while.
 */

/* After a start: a few attempts close together, in case the peer still holds the old link */
#define RECONNECT_ATTEMPTS 5U
/* After the peer went out of range: more of them, further and further apart */
#define RECONNECT_LOST_ATTEMPTS 12U
#define RECONNECT_DELAY_MS      5000U
/* After the peer ended the link: later, as it may have meant it */
#define RECONNECT_ENDED_DELAY_MS 10000U
#define RECONNECT_DELAY_MAX_MS   60000U

/* Why a link is gone */
enum reconnect_cause {
  /* The device ended it, or it failed */
  RECONNECT_CAUSE_OTHER,
  /* The peer ended it: on purpose, or because it turned its radio off, which some do not tell */
  RECONNECT_CAUSE_ENDED,
  /* The peer went out of range, or said it turned its radio off */
  RECONNECT_CAUSE_LOST,
};

enum reconnect_state {
  /* No sequence */
  RECONNECT_IDLE,
  /* The next attempt is due after a while */
  RECONNECT_WAITING,
  /* The peer is being paged */
  RECONNECT_PAGING,
  /* The link is up, and the service is not yet */
  RECONNECT_AWAITING_SERVICE,
};

/* What to do when the wait is over */
enum reconnect_action {
  RECONNECT_NOTHING,
  RECONNECT_PAGE,
  RECONNECT_CONNECT_SERVICE,
};

struct reconnect {
  enum reconnect_state state;
  /* Attempts left after the one in course */
  uint8_t attempts;
  /* Time to the next attempt, doubled each time when the link was lost or ended */
  uint32_t delay_ms;
  bool backoff;
};

/*
 * The functions that return a time start a wait: the caller has
 * pbl_bt_link__reconnect_timeout() called after that long, in ms. 0 is no wait.
 */

/* Starts a sequence, as after a start: the first attempt is due at once. */
void pbl_bt_link__reconnect_begin(struct reconnect *reconnect);

/* The application pages the peer itself: a sequence under way goes on from there. */
void pbl_bt_link__reconnect_paging(struct reconnect *reconnect);

/* The application wants no connection, or the service is connected: the sequence is over. */
void pbl_bt_link__reconnect_end(struct reconnect *reconnect);

/* A wait is over. */
enum reconnect_action pbl_bt_link__reconnect_timeout(struct reconnect *reconnect, bool link_up,
                                                     bool service_up);

/* The peer could not be paged. */
uint32_t pbl_bt_link__reconnect_page_failed(struct reconnect *reconnect);

/* The link is up, whoever asked for it. */
void pbl_bt_link__reconnect_link_up(struct reconnect *reconnect);

/* The service could not be connected. */
uint32_t pbl_bt_link__reconnect_service_failed(struct reconnect *reconnect);

/* The link is gone. */
uint32_t pbl_bt_link__reconnect_link_down(struct reconnect *reconnect, enum reconnect_cause cause);
