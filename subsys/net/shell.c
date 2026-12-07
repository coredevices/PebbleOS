/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/net/dns.h>
#include <pbl/net/net.h>
#include <pbl/net/sntp.h>
#include <pbl/shell/shell.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>
#include <pbl/util/time.h>

#define PING_COUNT_DEF  4UL
#define PING_COUNT_MAX  1000UL
#define PING_LEN        56U
#define PING_TIMEOUT_MS 1000U
#define PING_GAP_MS     1000U

#define RESOLVE_ADDRS      4U
#define RESOLVE_TIMEOUT_MS 5000U
#define RESOLVE_NAME_LEN   254U

#define SNTP_TIMEOUT_MS 5000U

#define IPV4_STR_LEN 16U
#define IPV6_STR_LEN 40U

// Dotted decimal, each part 0 to 255 without leading zeros
static bool prv_parse_ipv4(const char *s, struct pbl_net_ipv4_addr *a) {
  for (size_t i = 0U; i < sizeof(a->b); i++) {
    unsigned int v = 0U;
    size_t digits = 0U;

    while (*s >= '0' && *s <= '9') {
      if (digits > 0U && v == 0U) {
        return false;
      }
      v = v * 10U + (unsigned int)(*s - '0');
      if (v > 255U || ++digits > 3U) {
        return false;
      }
      s++;
    }

    if (digits == 0U || *s != (i + 1U < sizeof(a->b) ? '.' : '\0')) {
      return false;
    }
    a->b[i] = (uint8_t)v;
    s++;
  }

  return true;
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
static bool prv_parse_ipv6(const char *s, struct pbl_net_ipv6_addr *a) {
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
        return false;
      }
      s++;
    }

    if (digits == 0U || n == PBL_ARRAY_SIZE(groups)) {
      return false;
    }
    groups[n++] = (uint16_t)v;

    if (*s == '\0') {
      break;
    }
    if (*s != ':') {
      return false;
    }
    s++;
    if (*s == ':') {
      if (gap >= 0) {
        return false;
      }
      gap = (int)n;
      s++;
    } else if (*s == '\0') {
      return false;
    }
  }

  if ((gap < 0 && n != PBL_ARRAY_SIZE(groups)) || (gap >= 0 && n == PBL_ARRAY_SIZE(groups))) {
    return false;
  }

  memset(a->b, 0, sizeof(a->b));
  for (size_t i = 0U; i < n; i++) {
    size_t pos = (gap >= 0 && i >= (size_t)gap) ? i + PBL_ARRAY_SIZE(groups) - n : i;

    pbl_put_be16(groups[i], &a->b[pos * 2U]);
  }

  return true;
}

static void prv_ipv4_str(const struct pbl_net_ipv4_addr *a, char buf[IPV4_STR_LEN]) {
  snprintf(buf, IPV4_STR_LEN, "%u.%u.%u.%u", a->b[0], a->b[1], a->b[2], a->b[3]);
}

// The longest run of two or more zero groups shortened to "::" (RFC 5952)
static void prv_ipv6_str(const struct pbl_net_ipv6_addr *a, char buf[IPV6_STR_LEN]) {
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
      pos += (size_t)snprintf(&buf[pos], IPV6_STR_LEN - pos, "::");
      i += best_len - 1U;
      continue;
    }
    pos += (size_t)snprintf(&buf[pos], IPV6_STR_LEN - pos, "%s%x",
                            (i == 0U || (best_len >= 2U && i == best + best_len)) ? "" : ":",
                            pbl_get_be16(&a->b[i * 2U]));
  }
}

static int prv_cmd_ipv4(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_ipv4_config cfg;
  char addr[IPV4_STR_LEN], gw[IPV4_STR_LEN];

  if (pbl_net_get_ipv4(&cfg) != 0) {
    pbl_shell_print(sh, "no address");
    return 0;
  }

  prv_ipv4_str(&cfg.addr, addr);
  if (cfg.gateway.b[0] == 0U) {
    pbl_shell_print(sh, "%s/%u", addr, cfg.prefix_len);
  } else {
    prv_ipv4_str(&cfg.gateway, gw);
    pbl_shell_print(sh, "%s/%u via %s", addr, cfg.prefix_len, gw);
  }

  return 0;
}

static int prv_cmd_ipv4_set(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_ipv4_config cfg = {0};
  char addr[IPV4_STR_LEN];
  char *slash = strchr(argv[1], '/');
  unsigned long len;
  int ret;

  if (slash == nullptr || (size_t)(slash - argv[1]) >= sizeof(addr) ||
      pbl_shell_strtoul(slash + 1, &len) != 0 || len > 32UL) {
    pbl_shell_error(sh, "invalid address '%s', not <address>/<prefix length>", argv[1]);
    return -EINVAL;
  }

  memcpy(addr, argv[1], (size_t)(slash - argv[1]));
  addr[slash - argv[1]] = '\0';
  cfg.prefix_len = (uint8_t)len;
  if (!prv_parse_ipv4(addr, &cfg.addr) || (argc > 2 && !prv_parse_ipv4(argv[2], &cfg.gateway))) {
    pbl_shell_error(sh, "invalid address");
    return -EINVAL;
  }

  ret = pbl_net_set_ipv4(&cfg);
  if (ret != 0) {
    pbl_shell_error(sh, "setting the address failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_ipv4_clear(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret = pbl_net_clear_ipv4();

  if (ret != 0) {
    pbl_shell_error(sh, "clearing the address failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_ipv4_dhcp(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret = pbl_net_dhcp_start();

  if (ret != 0) {
    pbl_shell_error(sh, "starting DHCP failed (%d)", ret);
  }

  return ret;
}

static void prv_print_sockaddr(const struct pbl_shell *sh, const struct pbl_net_sockaddr *sa) {
  char buf[IPV6_STR_LEN];

  if (sa->family == PBL_NET_IPV6) {
    prv_ipv6_str(&sa->ipv6, buf);
  } else {
    prv_ipv4_str(&sa->ipv4, buf);
  }
  pbl_shell_print(sh, "%s", buf);
}

static int prv_cmd_dns(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_sockaddr servers[CONFIG_NET_DNS_SERVERS];
  size_t n = pbl_net_get_dns(servers, PBL_ARRAY_SIZE(servers));

  if (n == 0U) {
    pbl_shell_print(sh, "no server");
  }

  for (size_t i = 0U; i < n; i++) {
    prv_print_sockaddr(sh, &servers[i]);
  }

  return 0;
}

// A command that blocks, on a thread of its own: resolving and asking for the time need more stack
// than the system work queue has, and would hold it as long as they wait
static struct {
  const struct pbl_shell *sh;
  char arg[RESOLVE_NAME_LEN];
  bool set;
} s_job;

PBL_THREAD_STACK_DEFINE(s_job_stack, CONFIG_NET_SHELL_THREAD_STACK_SIZE);
static struct pbl_thread s_job_thread;
static PBL_WORKQ_DEFINE(s_job_workq);

static void prv_job_done(int ret) {
  const struct pbl_shell *sh = s_job.sh;

  s_job.sh = nullptr;
  pbl_shell_cmd_done(sh, ret);
}

static int prv_job_submit(const struct pbl_shell *sh, const char *arg, struct pbl_work *work) {
  static bool started;
  int ret;

  if (s_job.sh != nullptr) {
    pbl_shell_error(sh, "a command is in progress");
    return -EBUSY;
  }

  if (strlen(arg) >= sizeof(s_job.arg)) {
    pbl_shell_error(sh, "invalid name '%s'", arg);
    return -EINVAL;
  }

  if (!started) {
    const struct pbl_thread_attr attr = {
      .name = "net_shell",
      .entry = pbl_workq_thread,
      .arg = &s_job_workq,
      .prio = CONFIG_NET_SHELL_THREAD_PRIO,
      .privileged = true,
      .stack = s_job_stack,
      .stack_size = sizeof(s_job_stack),
    };

    ret = pbl_thread_create(&s_job_thread, &attr);
    if (ret != 0) {
      pbl_shell_error(sh, "starting the shell thread failed (%d)", ret);
      return ret;
    }
    started = true;
  }

  s_job.sh = sh;
  strcpy(s_job.arg, arg);
  pbl_work_submit(&s_job_workq, work);

  return -EINPROGRESS;
}

static void prv_resolve(struct pbl_work *work) {
  static const enum pbl_net_family families[] = {PBL_NET_IPV4, PBL_NET_IPV6};
  const struct pbl_shell *sh = s_job.sh;
  struct pbl_net_sockaddr addrs[RESOLVE_ADDRS];
  int found = 0;
  int ret = 0;

  for (size_t f = 0U; f < PBL_ARRAY_SIZE(families); f++) {
    ret = pbl_net_resolve(s_job.arg, families[f], addrs, PBL_ARRAY_SIZE(addrs),
                          PBL_MSEC(RESOLVE_TIMEOUT_MS));
    if (ret == -EINVAL) {
      break;
    }

    for (int i = 0; i < ret; i++) {
      prv_print_sockaddr(sh, &addrs[i]);
      found++;
    }
  }

  if (found == 0) {
    pbl_shell_error(sh, "resolving '%s' failed (%d)", s_job.arg, ret);
    ret = ret < 0 ? ret : -ENOENT;
  } else {
    ret = 0;
  }

  prv_job_done(ret);
}

static PBL_WORK_DEFINE(s_resolve_work, prv_resolve);

static int prv_cmd_resolve(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_job_submit(sh, argv[1], &s_resolve_work);
}

#ifdef CONFIG_NET_SNTP
// An address, or the first address of a name, IPv4 first
static int prv_address_of(const char *s, struct pbl_net_sockaddr *a) {
  int ret;

  memset(a, 0, sizeof(*a));
  if (prv_parse_ipv4(s, &a->ipv4)) {
    a->family = PBL_NET_IPV4;
    return 0;
  }
  if (prv_parse_ipv6(s, &a->ipv6)) {
    a->family = PBL_NET_IPV6;
    return 0;
  }

  ret = pbl_net_resolve(s, PBL_NET_IPV4, a, 1U, PBL_MSEC(RESOLVE_TIMEOUT_MS));
  if (ret <= 0 && ret != -EINVAL) {
    ret = pbl_net_resolve(s, PBL_NET_IPV6, a, 1U, PBL_MSEC(RESOLVE_TIMEOUT_MS));
  }

  return ret < 0 ? ret : (ret == 0 ? -ENOENT : 0);
}

static void prv_sntp(struct pbl_work *work) {
  const struct pbl_shell *sh = s_job.sh;
  struct pbl_net_sockaddr server;
  struct pbl_net_sntp_time t;
  struct pbl_tm tm;
  time_t secs;
  int ret;

  ret = prv_address_of(s_job.arg, &server);
  if (ret != 0) {
    pbl_shell_error(sh, "resolving '%s' failed (%d)", s_job.arg, ret);
    prv_job_done(ret);
    return;
  }

  ret = pbl_net_sntp_query(&server, &t, PBL_MSEC(SNTP_TIMEOUT_MS));
  if (ret != 0) {
    pbl_shell_error(sh, "asking '%s' failed (%d)", s_job.arg, ret);
    prv_job_done(ret);
    return;
  }

  // As it is now, not when the answer came
  t.utc_ms += pbl_uptime_ms() - t.uptime_ms;
  secs = (time_t)(t.utc_ms / 1000U);
  (void)pbl_gmtime_r(&secs, &tm);
  pbl_shell_print(sh, "%04d-%02d-%02d %02d:%02d:%02d.%03u UTC, delay %" PRIu32 " ms",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
                  (unsigned int)(t.utc_ms % 1000U), t.delay_ms);

  if (s_job.set) {
    pbl_realtime_set(secs);
    pbl_shell_print(sh, "clock set");
  }

  prv_job_done(0);
}

static PBL_WORK_DEFINE(s_sntp_work, prv_sntp);

static int prv_cmd_sntp(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (argc > 2 && strcmp(argv[2], "set") != 0) {
    pbl_shell_error(sh, "invalid argument '%s'", argv[2]);
    return -EINVAL;
  }

  s_job.set = argc > 2;

  return prv_job_submit(sh, argv[1], &s_sntp_work);
}
#endif

static int prv_cmd_ipv6(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_ipv6_addr addrs[CONFIG_NET_IPV6_ADDRS];
  size_t n = pbl_net_get_ipv6(addrs, PBL_ARRAY_SIZE(addrs));
  char buf[IPV6_STR_LEN];

  if (n == 0U) {
    pbl_shell_print(sh, "no address");
  }

  for (size_t i = 0U; i < n; i++) {
    prv_ipv6_str(&addrs[i], buf);
    pbl_shell_print(sh, "%s", buf);
  }

  return 0;
}

static int prv_cmd_stats(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_stats stats;

  pbl_net_get_stats(&stats);
  pbl_shell_print(sh, "rx dropped: %" PRIu32, stats.rx_dropped);
  pbl_shell_print(sh, "tx dropped: %" PRIu32, stats.tx_dropped);
  pbl_shell_print(sh, "IPv4 address conflicts: %" PRIu32, stats.arp_conflicts);
  pbl_shell_print(sh, "IPv6 duplicate addresses: %" PRIu32, stats.dad_failures);

  return 0;
}

// A ping in progress: each request is sent, and its outcome reported, on the system work queue
static struct {
  const struct pbl_shell *sh;
  bool v6;
  struct pbl_net_ipv4_addr a4;
  struct pbl_net_ipv6_addr a6;
  char addr[IPV6_STR_LEN];
  unsigned long seq;
  unsigned long count;
  unsigned long received;
  int result;
  uint32_t rtt_ms;
} s_ping;

static void prv_ping_send(struct pbl_work *work);
static void prv_ping_report(struct pbl_work *work);

static PBL_DELAYED_WORK_DEFINE(s_ping_next, prv_ping_send);
static PBL_WORK_DEFINE(s_ping_outcome, prv_ping_report);

static void prv_ping_cb(int result, uint32_t rtt_ms, void *arg) {
  s_ping.result = result;
  s_ping.rtt_ms = rtt_ms;
  pbl_work_submit(&pbl_sys_workq, &s_ping_outcome);
}

static int prv_ping_start(void) {
  return s_ping.v6 ? pbl_net_ping_ipv6(&s_ping.a6, PING_LEN, PING_TIMEOUT_MS, prv_ping_cb, nullptr)
                   : pbl_net_ping_ipv4(&s_ping.a4, PING_LEN, PING_TIMEOUT_MS, prv_ping_cb, nullptr);
}

static void prv_ping_done(int ret) {
  const struct pbl_shell *sh = s_ping.sh;

  s_ping.sh = nullptr;
  pbl_shell_cmd_done(sh, ret);
}

static void prv_ping_send(struct pbl_work *work) {
  int ret = prv_ping_start();

  if (ret != 0) {
    pbl_shell_error(s_ping.sh, "sending failed (%d)", ret);
    prv_ping_done(ret);
  }
}

static void prv_ping_report(struct pbl_work *work) {
  if (s_ping.result == 0) {
    s_ping.received++;
    pbl_shell_print(s_ping.sh, "reply from %s: seq=%lu time=%" PRIu32 " ms", s_ping.addr,
                    s_ping.seq, s_ping.rtt_ms);
  } else {
    pbl_shell_print(s_ping.sh, "no reply: seq=%lu", s_ping.seq);
  }

  if (++s_ping.seq < s_ping.count) {
    pbl_delayed_work_schedule(&pbl_sys_workq, &s_ping_next, PBL_MSEC(PING_GAP_MS));
    return;
  }

  pbl_shell_print(s_ping.sh, "%lu sent, %lu received", s_ping.count, s_ping.received);
  prv_ping_done(0);
}

static int prv_cmd_ping(const struct pbl_shell *sh, size_t argc, char **argv) {
  unsigned long count = PING_COUNT_DEF;
  int ret;

  if (s_ping.sh != nullptr) {
    pbl_shell_error(sh, "a ping is in progress");
    return -EBUSY;
  }

  if (strlen(argv[1]) >= sizeof(s_ping.addr)) {
    pbl_shell_error(sh, "invalid address '%s'", argv[1]);
    return -EINVAL;
  }

  if (prv_parse_ipv4(argv[1], &s_ping.a4)) {
    s_ping.v6 = false;
  } else if (prv_parse_ipv6(argv[1], &s_ping.a6)) {
    s_ping.v6 = true;
  } else {
    pbl_shell_error(sh, "invalid address '%s'", argv[1]);
    return -EINVAL;
  }

  if (argc > 2 &&
      (pbl_shell_strtoul(argv[2], &count) != 0 || count == 0UL || count > PING_COUNT_MAX)) {
    pbl_shell_error(sh, "invalid count '%s' (1-%lu)", argv[2], PING_COUNT_MAX);
    return -EINVAL;
  }

  s_ping.sh = sh;
  strcpy(s_ping.addr, argv[1]);
  s_ping.seq = 0UL;
  s_ping.count = count;
  s_ping.received = 0UL;

  ret = prv_ping_start();
  if (ret != 0) {
    s_ping.sh = nullptr;
    pbl_shell_error(sh, "sending failed (%d)", ret);
    return ret;
  }

  return -EINPROGRESS;
}

static const struct pbl_shell_cmd sub_net_ipv4[] = {
  PBL_SHELL_CMD_ARG(set, nullptr, "Set the address: <address>/<prefix length> [gateway]",
                    prv_cmd_ipv4_set, 2, 1),
  PBL_SHELL_CMD_ARG(clear, nullptr, "Clear the address, back to a link-local one",
                    prv_cmd_ipv4_clear, 1, 0),
  PBL_SHELL_CMD_ARG(dhcp, nullptr, "Take the address from DHCP", prv_cmd_ipv4_dhcp, 1, 0),
  PBL_SHELL_SUBCMD_SET_END,
};

static const struct pbl_shell_cmd sub_net[] = {
  PBL_SHELL_CMD_ARG(ipv4, sub_net_ipv4, "Show the IPv4 address", prv_cmd_ipv4, 1, 0),
  PBL_SHELL_CMD_ARG(ipv6, nullptr, "Show the IPv6 addresses", prv_cmd_ipv6, 1, 0),
  PBL_SHELL_CMD_ARG(dns, nullptr, "Show the DNS servers", prv_cmd_dns, 1, 0),
  PBL_SHELL_CMD_ARG(resolve, nullptr, "Resolve a name: <name>", prv_cmd_resolve, 2, 0),
#ifdef CONFIG_NET_SNTP
  PBL_SHELL_CMD_ARG(sntp, nullptr, "Ask an NTP server for the time: <server> [set]", prv_cmd_sntp,
                    2, 1),
#endif
  PBL_SHELL_CMD_ARG(stats, nullptr, "Show the counters", prv_cmd_stats, 1, 0),
  PBL_SHELL_CMD_ARG(ping, nullptr, "Send echo requests: <address> [count]", prv_cmd_ping, 2, 1),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(net, sub_net, "Network", nullptr);
