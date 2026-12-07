/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/net/net.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

// Dotted decimal, each part 0 to 255 without leading zeros
int pbl_net_ipv4_from_str(const char *s, struct pbl_net_ipv4_addr *a) {
  struct pbl_net_ipv4_addr out;

  for (size_t i = 0U; i < sizeof(out.b); i++) {
    unsigned int v = 0U;
    size_t digits = 0U;

    while (*s >= '0' && *s <= '9') {
      if (digits > 0U && v == 0U) {
        return -EINVAL;
      }
      v = v * 10U + (unsigned int)(*s - '0');
      if (v > 255U || ++digits > 3U) {
        return -EINVAL;
      }
      s++;
    }

    if (digits == 0U || *s != (i + 1U < sizeof(out.b) ? '.' : '\0')) {
      return -EINVAL;
    }
    out.b[i] = (uint8_t)v;
    s++;
  }

  *a = out;

  return 0;
}

static int prv_hex(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

// Groups of up to four hex digits, with at most one "::" for a run of zero groups
int pbl_net_ipv6_from_str(const char *s, struct pbl_net_ipv6_addr *a) {
  uint16_t groups[8];
  size_t n = 0U;
  int gap = -1;

  if (s[0] == ':' && s[1] == ':') {
    gap = 0;
    s += 2;
  }

  while (*s != '\0') {
    unsigned int v = 0U;
    size_t digits = 0U;

    while (prv_hex(*s) >= 0) {
      v = (v << 4) | (unsigned int)prv_hex(*s);
      if (++digits > 4U) {
        return -EINVAL;
      }
      s++;
    }

    if (digits == 0U || n == PBL_ARRAY_SIZE(groups)) {
      return -EINVAL;
    }
    groups[n++] = (uint16_t)v;

    if (*s == '\0') {
      break;
    }
    if (*s != ':') {
      return -EINVAL;
    }
    s++;
    if (*s == ':') {
      if (gap >= 0) {
        return -EINVAL;
      }
      gap = (int)n;
      s++;
    } else if (*s == '\0') {
      return -EINVAL;
    }
  }

  if ((gap < 0 && n != PBL_ARRAY_SIZE(groups)) || (gap >= 0 && n == PBL_ARRAY_SIZE(groups))) {
    return -EINVAL;
  }

  memset(a->b, 0, sizeof(a->b));
  for (size_t i = 0U; i < n; i++) {
    size_t pos = (gap >= 0 && i >= (size_t)gap) ? i + PBL_ARRAY_SIZE(groups) - n : i;

    pbl_put_be16(groups[i], &a->b[pos * 2U]);
  }

  return 0;
}

void pbl_net_ipv4_to_str(const struct pbl_net_ipv4_addr *a, char buf[PBL_NET_IPV4_STR_LEN]) {
  snprintf(buf, PBL_NET_IPV4_STR_LEN, "%u.%u.%u.%u", a->b[0], a->b[1], a->b[2], a->b[3]);
}

// The longest run of two or more zero groups shortened to "::" (RFC 5952)
void pbl_net_ipv6_to_str(const struct pbl_net_ipv6_addr *a, char buf[PBL_NET_IPV6_STR_LEN]) {
  size_t best = 0U, best_len = 0U;
  size_t pos = 0U;

  for (size_t i = 0U; i < 8U;) {
    size_t len = 0U;

    while (i + len < 8U && pbl_get_be16(&a->b[(i + len) * 2U]) == 0U) {
      len++;
    }
    if (len > best_len) {
      best = i;
      best_len = len;
    }
    i += len > 0U ? len : 1U;
  }

  for (size_t i = 0U; i < 8U; i++) {
    if (best_len >= 2U && i == best) {
      pos += (size_t)snprintf(&buf[pos], PBL_NET_IPV6_STR_LEN - pos, "::");
      i += best_len - 1U;
      continue;
    }
    pos += (size_t)snprintf(&buf[pos], PBL_NET_IPV6_STR_LEN - pos, "%s%x",
                            (i == 0U || (best_len >= 2U && i == best + best_len)) ? "" : ":",
                            pbl_get_be16(&a->b[i * 2U]));
  }
}
