/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"

#include <string.h>

#include <pbl/logging/logging.h>

PBL_LOG_MODULE_DECLARE(net, CONFIG_NET_LOG_LEVEL);

// RFC 3927, section 9
#define PROBE_WAIT_MS          1000U
#define PROBE_NUM              3U
#define PROBE_MIN_MS           1000U
#define PROBE_MAX_MS           2000U
#define ANNOUNCE_WAIT_MS       2000U
#define ANNOUNCE_NUM           2U
#define ANNOUNCE_INTERVAL_MS   2000U
#define MAX_CONFLICTS          10U
#define RATE_LIMIT_INTERVAL_MS 60000U
#define DEFEND_INTERVAL_MS     10000U

// 169.254.1.0 to 169.254.254.255
#define FIRST_HOST 0x0100U
#define NUM_HOSTS  (0xFF00U - FIRST_HOST)

enum prv_state {
  STATE_OFF,
  // Waiting to probe the candidate
  STATE_WAIT,
  STATE_PROBE,
  // Claimed: announcing it, then defending it
  STATE_ANNOUNCE,
  STATE_BOUND,
};

static struct {
  uint8_t state;
  uint8_t sent;
  uint8_t conflicts;
  struct pbl_net_ipv4_addr addr;
  uint64_t next_ms;
  // 0 before the first defense
  uint64_t defended_ms;
} s_ll;

static const struct pbl_net_ipv4_addr s_unspecified;

static uint32_t prv_rand(uint32_t max) {
  uint32_t r = 0U;

  (void)pbl_net__random_u32(&r);

  return max == 0U ? 0U : r % max;
}

// The first candidate comes from the MAC address, so a host mostly gets the same one on every
// boot; those after a conflict are random
static void prv_pick(const struct pbl_net__if *nif, bool first) {
  static const uint8_t key[16];
  uint32_t host;

  if (first) {
    host = (uint32_t)(pbl_net__siphash(key, nif->mac, sizeof(nif->mac)) % NUM_HOSTS);
  } else {
    host = prv_rand(NUM_HOSTS);
  }

  host += FIRST_HOST;
  s_ll.addr = (struct pbl_net_ipv4_addr){{169U, 254U, (uint8_t)(host >> 8), (uint8_t)host}};
}

static void prv_wait(uint64_t now) {
  s_ll.state = STATE_WAIT;
  s_ll.sent = 0U;
  s_ll.defended_ms = 0U;
  s_ll.next_ms = now + prv_rand(PROBE_WAIT_MS);
  if (s_ll.conflicts >= MAX_CONFLICTS) {
    s_ll.next_ms += RATE_LIMIT_INTERVAL_MS;
  }
}

// Returns whether the address was in use
static bool prv_release(struct pbl_net__if *nif) {
  if (!nif->ipv4_ll) {
    return false;
  }

  nif->ipv4_set = false;
  nif->ipv4_ll = false;
  memset(&nif->ipv4_addr, 0, sizeof(nif->ipv4_addr));
  memset(&nif->ipv4_mask, 0, sizeof(nif->ipv4_mask));

  return true;
}

static void prv_conflict(struct pbl_net__if *nif) {
  nif->stats.arp_conflicts++;
  if (s_ll.conflicts < MAX_CONFLICTS) {
    s_ll.conflicts++;
  }
  PBL_LOG_WRN("IPv4 link-local address conflict");

  // Another host has it now: nothing more goes from it
  if (prv_release(nif)) {
    pbl_net__arp_cancel(nif);
  }
  prv_pick(nif, false);
  prv_wait(pbl_net__now_ms());
}

void pbl_net__ipv4ll_reset(void) {
  s_ll = (typeof(s_ll)){0};
}

void pbl_net__ipv4ll_start(struct pbl_net__if *nif) {
  if (nif->ipv4_set) {
    return;
  }

  if (s_ll.state == STATE_OFF) {
    prv_pick(nif, true);
  }
  prv_wait(pbl_net__now_ms());
}

void pbl_net__ipv4ll_stop(struct pbl_net__if *nif) {
  (void)prv_release(nif);
  s_ll.state = STATE_OFF;
}

void pbl_net__ipv4ll_link_up(struct pbl_net__if *nif) {
  // Another link may hold the address: it is checked again
  if (s_ll.state != STATE_OFF) {
    (void)prv_release(nif);
    prv_wait(pbl_net__now_ms());
  }
}

bool pbl_net__ipv4ll_arp_input(struct pbl_net__if *nif, bool request,
                               const uint8_t sha[PBL_NET__MAC_LEN],
                               const struct pbl_net_ipv4_addr *spa,
                               const struct pbl_net_ipv4_addr *tpa) {
  uint64_t now = pbl_net__now_ms();

  if (memcmp(sha, nif->mac, PBL_NET__MAC_LEN) == 0) {
    return false;
  }

  switch (s_ll.state) {
    case STATE_WAIT:
    case STATE_PROBE:
      // Another host has the candidate, or probes it too
      if (memcmp(spa->b, s_ll.addr.b, sizeof(spa->b)) == 0 ||
          (request && memcmp(spa->b, s_unspecified.b, sizeof(spa->b)) == 0 &&
           memcmp(tpa->b, s_ll.addr.b, sizeof(tpa->b)) == 0)) {
        prv_conflict(nif);
        return true;
      }
      return false;
    case STATE_ANNOUNCE:
    case STATE_BOUND:
      if (memcmp(spa->b, s_ll.addr.b, sizeof(spa->b)) != 0) {
        return false;
      }
      // Defended once in a while; a second conflict soon after gives the address up
      if (s_ll.defended_ms == 0U || now - s_ll.defended_ms >= DEFEND_INTERVAL_MS) {
        nif->stats.arp_conflicts++;
        s_ll.defended_ms = now;
        (void)pbl_net__arp_request(nif, &s_ll.addr, &s_ll.addr);
      } else {
        prv_conflict(nif);
      }
      return true;
    default:
      return false;
  }
}

void pbl_net__ipv4ll_tick(struct pbl_net__if *nif) {
  uint64_t now = pbl_net__now_ms();

  if (s_ll.state == STATE_OFF || !nif->link_up || now < s_ll.next_ms) {
    return;
  }

  switch (s_ll.state) {
    case STATE_WAIT:
      s_ll.state = STATE_PROBE;
      [[fallthrough]];
    case STATE_PROBE:
      if (s_ll.sent < PROBE_NUM) {
        (void)pbl_net__arp_request(nif, &s_unspecified, &s_ll.addr);
        s_ll.sent++;
        s_ll.next_ms =
            now + (s_ll.sent < PROBE_NUM ? PROBE_MIN_MS + prv_rand(PROBE_MAX_MS - PROBE_MIN_MS)
                                         : ANNOUNCE_WAIT_MS);
        break;
      }
      // Nobody objected: the address is ours
      nif->ipv4_addr = s_ll.addr;
      nif->ipv4_mask = (struct pbl_net_ipv4_addr){{255U, 255U, 0U, 0U}};
      nif->ipv4_gw = s_unspecified;
      nif->ipv4_set = true;
      nif->ipv4_ll = true;
      s_ll.conflicts = 0U;
      s_ll.state = STATE_ANNOUNCE;
      s_ll.sent = 0U;
      PBL_LOG_DBG("IPv4 link-local address taken");
      [[fallthrough]];
    case STATE_ANNOUNCE:
      (void)pbl_net__arp_request(nif, &s_ll.addr, &s_ll.addr);
      s_ll.sent++;
      s_ll.next_ms = now + ANNOUNCE_INTERVAL_MS;
      if (s_ll.sent >= ANNOUNCE_NUM) {
        s_ll.state = STATE_BOUND;
      }
      break;
    default:
      break;
  }
}
