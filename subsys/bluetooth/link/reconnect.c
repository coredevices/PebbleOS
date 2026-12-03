/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "reconnect.h"

/* What was tried failed: again after a while, if there are attempts left. */
static uint32_t prv_retry(struct reconnect *reconnect) {
  const uint32_t delay_ms = reconnect->delay_ms;

  if (reconnect->attempts == 0U) {
    reconnect->state = RECONNECT_IDLE;
    return 0U;
  }

  reconnect->attempts--;
  reconnect->state = RECONNECT_WAITING;
  if (reconnect->backoff) {
    reconnect->delay_ms =
        2U * delay_ms < RECONNECT_DELAY_MAX_MS ? 2U * delay_ms : RECONNECT_DELAY_MAX_MS;
  }

  return delay_ms;
}

void pbl_bt_link__reconnect_begin(struct reconnect *reconnect) {
  *reconnect = (struct reconnect){
    .state = RECONNECT_WAITING,
    .attempts = RECONNECT_ATTEMPTS,
    .delay_ms = RECONNECT_DELAY_MS,
  };
}

void pbl_bt_link__reconnect_paging(struct reconnect *reconnect) {
  if (reconnect->state == RECONNECT_IDLE) {
    reconnect->attempts = 0U;
    reconnect->delay_ms = RECONNECT_DELAY_MS;
    reconnect->backoff = false;
  }
  reconnect->state = RECONNECT_PAGING;
}

void pbl_bt_link__reconnect_end(struct reconnect *reconnect) {
  reconnect->state = RECONNECT_IDLE;
  reconnect->attempts = 0U;
}

enum reconnect_action pbl_bt_link__reconnect_timeout(struct reconnect *reconnect, bool link_up,
                                                     bool service_up) {
  /*
   * A wait the peer overtook by connecting: it had this long to bring its service, which is
   * connected for it if it did not
   */
  if (reconnect->state == RECONNECT_AWAITING_SERVICE && link_up && !service_up) {
    return RECONNECT_CONNECT_SERVICE;
  }

  /* A wait that was overtaken otherwise: the application took over */
  if (reconnect->state != RECONNECT_WAITING) {
    return RECONNECT_NOTHING;
  }

  if (service_up) {
    pbl_bt_link__reconnect_end(reconnect);
    return RECONNECT_NOTHING;
  }

  if (link_up) {
    reconnect->state = RECONNECT_AWAITING_SERVICE;
    return RECONNECT_CONNECT_SERVICE;
  }

  reconnect->state = RECONNECT_PAGING;

  return RECONNECT_PAGE;
}

uint32_t pbl_bt_link__reconnect_page_failed(struct reconnect *reconnect) {
  if (reconnect->state != RECONNECT_PAGING) {
    return 0U;
  }

  return prv_retry(reconnect);
}

void pbl_bt_link__reconnect_link_up(struct reconnect *reconnect) {
  if (reconnect->state != RECONNECT_IDLE) {
    reconnect->state = RECONNECT_AWAITING_SERVICE;
  }
}

uint32_t pbl_bt_link__reconnect_service_failed(struct reconnect *reconnect) {
  /* If the link went first, the next attempt is already due */
  if (reconnect->state != RECONNECT_AWAITING_SERVICE) {
    return 0U;
  }

  return prv_retry(reconnect);
}

uint32_t pbl_bt_link__reconnect_link_down(struct reconnect *reconnect, enum reconnect_cause cause) {
  /* Gone before the service came up, whatever the reason */
  if (reconnect->state == RECONNECT_AWAITING_SERVICE) {
    return prv_retry(reconnect);
  }

  /*
   * A peer that was lost may come back in range. One that ended the link may have turned its
   * radio off, and not come back by itself once it is on again
   */
  if (reconnect->state != RECONNECT_IDLE || cause == RECONNECT_CAUSE_OTHER) {
    return 0U;
  }

  *reconnect = (struct reconnect){
    .state = RECONNECT_WAITING,
    .attempts = RECONNECT_LOST_ATTEMPTS,
    .delay_ms = cause == RECONNECT_CAUSE_ENDED ? RECONNECT_ENDED_DELAY_MS : RECONNECT_DELAY_MS,
    .backoff = true,
  };

  return reconnect->delay_ms;
}
