/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "net_private.h"
#include "random.h"

#include <errno.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/net/sntp.h>
#include <pbl/net/socket.h>
#include <pbl/util/byteorder.h>

// SNTP client (RFC 4330, RFC 5905). An answer must repeat the random transmit timestamp of the
// query as its origin, as one from off the path cannot, and come from a server synchronized to a
// reference close enough; anything else is dropped or refused, as other clients do.

#define MSG_LEN 48U

#define LI_UNSYNC   3U
#define VERSION     4U
#define MODE_CLIENT 3U
#define MODE_SERVER 4U

#define STRATUM_KOD 0U
#define STRATUM_MAX 15U

#define OFF_ROOT_DELAY 4U
#define OFF_ROOT_DISP  8U
#define OFF_ORIGIN     24U
#define OFF_RECEIVE    32U
#define OFF_TRANSMIT   40U

// From 1900, NTP's epoch, to 1970
#define EPOCH_1970_S 2208988800ULL
// Past this root distance, half the root delay and the root dispersion, a server is not trusted
#define ROOT_DISTANCE_MAX_MS 5000U

// An NTP timestamp as milliseconds since 1970. Those with the top bit clear are past 2036, in the
// next era (RFC 4330 3). Returns false for one before 1970, or zero, which is no time.
static bool prv_timestamp_ms(const uint8_t *p, uint64_t *ms) {
  uint64_t s = pbl_get_be32(p);
  uint32_t frac = pbl_get_be32(&p[4]);

  if (s == 0U && frac == 0U) {
    return false;
  }
  if ((s & 0x80000000ULL) == 0U) {
    s += 1ULL << 32;
  }
  if (s < EPOCH_1970_S) {
    return false;
  }

  *ms = (s - EPOCH_1970_S) * 1000U + (((uint64_t)frac * 1000U) >> 32);

  return true;
}

// A 16.16 duration in milliseconds
static uint32_t prv_short_ms(const uint8_t *p) {
  return (uint32_t)(((uint64_t)pbl_get_be32(p) * 1000U) >> 16);
}

int pbl_net__sntp_parse(const uint8_t *msg, size_t len, const uint8_t nonce[8], uint64_t *rx_ms,
                        uint64_t *tx_ms) {
  uint8_t li, vn, mode, stratum;

  if (len < MSG_LEN) {
    return -EBADMSG;
  }

  li = msg[0] >> 6;
  vn = (msg[0] >> 3) & 0x7U;
  mode = msg[0] & 0x7U;
  stratum = msg[1];

  // Not the answer to the query
  if (mode != MODE_SERVER || vn < 3U || vn > 4U || memcmp(&msg[OFF_ORIGIN], nonce, 8U) != 0) {
    return -EBADMSG;
  }

  // Kiss-o'-death: the server will not answer
  if (stratum == STRATUM_KOD) {
    return -ECONNREFUSED;
  }

  if (li == LI_UNSYNC || stratum > STRATUM_MAX ||
      prv_short_ms(&msg[OFF_ROOT_DELAY]) / 2U + prv_short_ms(&msg[OFF_ROOT_DISP]) >
          ROOT_DISTANCE_MAX_MS) {
    return -EAGAIN;
  }

  if (!prv_timestamp_ms(&msg[OFF_RECEIVE], rx_ms) || !prv_timestamp_ms(&msg[OFF_TRANSMIT], tx_ms) ||
      *tx_ms < *rx_ms) {
    return -EBADMSG;
  }

  return 0;
}

int pbl_net_sntp_query(const struct pbl_net_sockaddr *server, struct pbl_net_sntp_time *time,
                       pbl_timeout_t timeout) {
  struct pbl_net_sockaddr to = *server;
  uint8_t msg[MSG_LEN];
  uint8_t nonce[8];
  uint64_t deadline = pbl_uptime_ticks() + timeout.ticks;
  uint64_t sent_ms, rx_ms, tx_ms;
  uint32_t r[2];
  int s, ret, len;

  if (to.family != PBL_NET_IPV4 && to.family != PBL_NET_IPV6) {
    return -EINVAL;
  }
  if (to.port == 0U) {
    to.port = PBL_NET_SNTP_PORT;
  }

  for (size_t i = 0U; i < 2U; i++) {
    ret = pbl_net__random_u32(&r[i]);
    if (ret != 0) {
      return ret;
    }
  }
  memcpy(nonce, r, sizeof(nonce));

  // Our time unknown, the transmit timestamp is the random value the answer has to repeat
  memset(msg, 0, sizeof(msg));
  msg[0] = (uint8_t)((VERSION << 3) | MODE_CLIENT);
  memcpy(&msg[OFF_TRANSMIT], nonce, sizeof(nonce));

  s = pbl_net_socket((enum pbl_net_family)to.family, PBL_NET_DGRAM);
  if (s < 0) {
    return s;
  }

  // Connected from a random port: datagrams from elsewhere never reach it
  sent_ms = pbl_net__now_ms();
  ret = pbl_net_connect(s, &to, PBL_NO_WAIT);
  if (ret == 0) {
    ret = pbl_net_send(s, msg, sizeof(msg), PBL_NO_WAIT);
  }

  while (ret >= 0) {
    pbl_timeout_t wait = timeout;

    // Datagrams that are not the answer do not start the wait over
    if (!pbl_timeout_is_forever(timeout)) {
      uint64_t now = pbl_uptime_ticks();

      wait = PBL_TICKS((pbl_tick_t)(now < deadline ? deadline - now : 0U));
    }

    len = pbl_net_recv(s, msg, sizeof(msg), wait);
    if (len == -EMSGSIZE) {
      continue;
    }
    if (len < 0) {
      ret = len == -EAGAIN ? -ETIMEDOUT : len;
      break;
    }
    ret = pbl_net__sntp_parse(msg, (size_t)len, nonce, &rx_ms, &tx_ms);
    if (ret != -EBADMSG) {
      break;
    }
    ret = 0;
  }

  (void)pbl_net_close(s);

  if (ret == 0) {
    uint64_t now = pbl_net__now_ms();
    uint64_t rtt = now - sent_ms;
    uint64_t held = tx_ms - rx_ms;

    // The answer took half the round trip the server did not hold it for
    time->delay_ms = (uint32_t)(rtt > held ? rtt - held : 0U);
    time->utc_ms = tx_ms + time->delay_ms / 2U;
    time->uptime_ms = now;
  }

  return ret;
}
