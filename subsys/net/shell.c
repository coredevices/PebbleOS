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
#include <pbl/net/http.h>
#include <pbl/net/net.h>
#include <pbl/net/sntp.h>
#ifdef CONFIG_NET_WIFI
#include <pbl/net/wifi.h>
#endif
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

#define HTTP_TIMEOUT_MS 10000U
#define HTTP_PRINT_MAX  2048U
#define HTTP_LINE_LEN   128U

// The interface a command is for: the one named first, taken off the arguments, else the first
static int prv_if_arg(size_t *argc, char ***argv) {
  int ifindex = *argc > 1U ? pbl_net_if_by_name((*argv)[1]) : -ENODEV;

  if (ifindex < 0) {
    return pbl_net_if_next(0);
  }

  (*argc)--;
  (*argv)++;

  return ifindex;
}

static int prv_cmd_if(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_if_info info;

  for (int i = pbl_net_if_next(0); i != 0; i = pbl_net_if_next(i)) {
    if (pbl_net_if_get_info(i, &info) != 0) {
      continue;
    }
    pbl_shell_print(sh, "%d: %s %s mtu %u metric %u %02x:%02x:%02x:%02x:%02x:%02x", i, info.name,
                    info.link_up ? "up" : "down", info.mtu, info.metric, info.mac[0], info.mac[1],
                    info.mac[2], info.mac[3], info.mac[4], info.mac[5]);
  }

  return 0;
}

static int prv_cmd_if_metric(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ifindex = pbl_net_if_by_name(argv[1]);
  unsigned long metric;

  if (ifindex < 0) {
    pbl_shell_error(sh, "no interface '%s'", argv[1]);
    return -ENODEV;
  }
  if (pbl_shell_strtoul(argv[2], &metric) != 0 || metric > UINT16_MAX) {
    pbl_shell_error(sh, "invalid metric '%s'", argv[2]);
    return -EINVAL;
  }

  return pbl_net_if_set_metric(ifindex, (uint16_t)metric);
}

static int prv_cmd_ipv4(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_ipv4_config cfg;
  char addr[PBL_NET_IPV4_STR_LEN], gw[PBL_NET_IPV4_STR_LEN];

  if (pbl_net_get_ipv4(prv_if_arg(&argc, &argv), &cfg) != 0) {
    pbl_shell_print(sh, "no address");
    return 0;
  }

  pbl_net_ipv4_to_str(&cfg.addr, addr);
  if (cfg.gateway.b[0] == 0U) {
    pbl_shell_print(sh, "%s/%u", addr, cfg.prefix_len);
  } else {
    pbl_net_ipv4_to_str(&cfg.gateway, gw);
    pbl_shell_print(sh, "%s/%u via %s", addr, cfg.prefix_len, gw);
  }

  return 0;
}

static int prv_cmd_ipv4_set(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ifindex = prv_if_arg(&argc, &argv);
  struct pbl_net_ipv4_config cfg = {0};
  char addr[PBL_NET_IPV4_STR_LEN];
  char *slash = argc > 1U ? strchr(argv[1], '/') : nullptr;
  unsigned long len;
  int ret;

  if (slash == nullptr || (size_t)(slash - argv[1]) >= sizeof(addr) ||
      pbl_shell_strtoul(slash + 1, &len) != 0 || len > 32UL) {
    pbl_shell_error(sh, "invalid address, not <address>/<prefix length>");
    return -EINVAL;
  }

  memcpy(addr, argv[1], (size_t)(slash - argv[1]));
  addr[slash - argv[1]] = '\0';
  cfg.prefix_len = (uint8_t)len;
  if (pbl_net_ipv4_from_str(addr, &cfg.addr) != 0 ||
      (argc > 2U && pbl_net_ipv4_from_str(argv[2], &cfg.gateway) != 0)) {
    pbl_shell_error(sh, "invalid address");
    return -EINVAL;
  }

  ret = pbl_net_set_ipv4(ifindex, &cfg);
  if (ret != 0) {
    pbl_shell_error(sh, "setting the address failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_ipv4_clear(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret = pbl_net_clear_ipv4(prv_if_arg(&argc, &argv));

  if (ret != 0) {
    pbl_shell_error(sh, "clearing the address failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_ipv4_dhcp(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret = pbl_net_dhcp_start(prv_if_arg(&argc, &argv));

  if (ret != 0) {
    pbl_shell_error(sh, "starting DHCP failed (%d)", ret);
  }

  return ret;
}

static void prv_print_sockaddr(const struct pbl_shell *sh, const struct pbl_net_sockaddr *sa) {
  char buf[PBL_NET_IPV6_STR_LEN];

  if (sa->family == PBL_NET_IPV6) {
    pbl_net_ipv6_to_str(&sa->ipv6, buf);
  } else {
    pbl_net_ipv4_to_str(&sa->ipv4, buf);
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

// A command that blocks, on a thread of its own: resolving, asking for the time and HTTP need more
// stack than the system work queue has, and would hold it as long as they wait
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
    pbl_shell_error(sh, "'%s' is too long", arg);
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
  if (pbl_net_ipv4_from_str(s, &a->ipv4) == 0) {
    a->family = PBL_NET_IPV4;
    return 0;
  }
  if (pbl_net_ipv6_from_str(s, &a->ipv6) == 0) {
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

#ifdef CONFIG_NET_HTTP
// The body as text, line by line, up to HTTP_PRINT_MAX bytes
static struct {
  char line[HTTP_LINE_LEN];
  size_t len;
  size_t total;
} s_http;

static void prv_http_flush(void) {
  if (s_http.len > 0U) {
    s_http.line[s_http.len] = '\0';
    pbl_shell_print(s_job.sh, "%s", s_http.line);
    s_http.len = 0U;
  }
}

static int prv_http_body(const void *data, size_t len, void *user) {
  const char *p = data;

  for (size_t i = 0U; i < len && s_http.total + i < HTTP_PRINT_MAX; i++) {
    if (p[i] == '\n' || s_http.len == sizeof(s_http.line) - 1U) {
      prv_http_flush();
    }
    if (p[i] != '\n' && p[i] != '\r') {
      s_http.line[s_http.len++] = p[i] >= ' ' && p[i] < 0x7f ? p[i] : '.';
    }
  }
  s_http.total += len;

  return 0;
}

#ifdef CONFIG_NET_SHELL_HTTPS
static const uint8_t s_https_ca[] = {
#embed CONFIG_NET_SHELL_HTTPS_CA
  , 0
};

static const struct pbl_net_tls_creds s_https_creds = {
  .ca = s_https_ca,
  .ca_len = sizeof(s_https_ca),
};
#endif

static void prv_http(struct pbl_work *work) {
  const struct pbl_shell *sh = s_job.sh;
  struct pbl_net_http_response resp = {.on_body = prv_http_body};
  struct pbl_net_http_request req = {.url = s_job.arg};
  int ret;

#ifdef CONFIG_NET_SHELL_HTTPS
  req.tls = &s_https_creds;
#endif
  s_http.len = 0U;
  s_http.total = 0U;

  ret = pbl_net_http_request(&req, &resp, PBL_MSEC(HTTP_TIMEOUT_MS));
  prv_http_flush();
  if (s_http.total > HTTP_PRINT_MAX) {
    pbl_shell_print(sh, "...");
  }

  if (ret != 0) {
    pbl_shell_error(sh, "getting '%s' failed (%d)", s_job.arg, ret);
  } else {
    pbl_shell_print(sh, "status %d, %zu bytes", resp.status, s_http.total);
  }

  prv_job_done(ret);
}

static PBL_WORK_DEFINE(s_http_work, prv_http);

static int prv_cmd_http(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_job_submit(sh, argv[1], &s_http_work);
}
#endif

static int prv_cmd_ipv6(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_ipv6_addr addrs[CONFIG_NET_IPV6_ADDRS];
  size_t n = pbl_net_get_ipv6(prv_if_arg(&argc, &argv), addrs, PBL_ARRAY_SIZE(addrs));
  char buf[PBL_NET_IPV6_STR_LEN];

  if (n == 0U) {
    pbl_shell_print(sh, "no address");
  }

  for (size_t i = 0U; i < n; i++) {
    pbl_net_ipv6_to_str(&addrs[i], buf);
    pbl_shell_print(sh, "%s", buf);
  }

  return 0;
}

static int prv_cmd_stats(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_net_stats stats;

  if (pbl_net_get_stats(prv_if_arg(&argc, &argv), &stats) != 0) {
    return -ENODEV;
  }
  pbl_shell_print(sh, "rx dropped: %" PRIu32, stats.rx_dropped);
  pbl_shell_print(sh, "tx dropped: %" PRIu32, stats.tx_dropped);
  pbl_shell_print(sh, "IPv4 address conflicts: %" PRIu32, stats.arp_conflicts);
  pbl_shell_print(sh, "IPv6 duplicate addresses: %" PRIu32, stats.dad_failures);
  pbl_shell_print(sh, "path MTUs lowered: %" PRIu32, stats.pmtu_updates);

  return 0;
}

// A ping in progress: each request is sent, and its outcome reported, on the system work queue
static struct {
  const struct pbl_shell *sh;
  bool v6;
  struct pbl_net_ipv4_addr a4;
  struct pbl_net_ipv6_addr a6;
  char addr[PBL_NET_IPV6_STR_LEN];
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

  if (pbl_net_ipv4_from_str(argv[1], &s_ping.a4) == 0) {
    s_ping.v6 = false;
  } else if (pbl_net_ipv6_from_str(argv[1], &s_ping.a6) == 0) {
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

#ifdef CONFIG_NET_WIFI
static const struct pbl_shell *s_scan_sh;

static int prv_wifi_ret(const struct pbl_shell *sh, int ret) {
  if (ret != 0) {
    pbl_shell_error(sh, "failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_wifi_start(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_wifi_ret(sh, pbl_net_wifi_start());
}

static int prv_cmd_wifi_stop(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_wifi_ret(sh, pbl_net_wifi_stop());
}

static void prv_wifi_scan_result(const struct pbl_net_wifi_scan_result *result, void *arg) {
  const struct pbl_shell *sh = s_scan_sh;
  char ssid[PBL_NET_WIFI_SSID_MAX + 1U];

  if (result == nullptr) {
    s_scan_sh = nullptr;
    pbl_shell_cmd_done(sh, 0);
    return;
  }

  for (size_t i = 0U; i < result->ssid_len; i++) {
    ssid[i] = (result->ssid[i] >= 0x20U && result->ssid[i] < 0x7fU) ? (char)result->ssid[i] : '?';
  }
  ssid[result->ssid_len] = '\0';

  pbl_shell_print(sh, "%02x:%02x:%02x:%02x:%02x:%02x %4u MHz %4d dBm %s %s", result->bssid[0],
                  result->bssid[1], result->bssid[2], result->bssid[3], result->bssid[4],
                  result->bssid[5], result->freq_mhz, result->rssi_dbm,
                  result->secure ? "secure" : "open  ", ssid);
}

static int prv_cmd_wifi_scan(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret;

  s_scan_sh = sh;
  ret = pbl_net_wifi_scan(prv_wifi_scan_result, nullptr);
  if (ret != 0) {
    return prv_wifi_ret(sh, ret);
  }

  return -EINPROGRESS;
}

static int prv_cmd_wifi_connect(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_wifi_ret(sh, pbl_net_wifi_connect(argv[1], (argc > 2) ? argv[2] : nullptr));
}

static int prv_cmd_wifi_ps(const struct pbl_shell *sh, size_t argc, char **argv) {
  bool enable = strcmp(argv[1], "on") == 0;

  if (!enable && strcmp(argv[1], "off") != 0) {
    pbl_shell_error(sh, "on or off");
    return -EINVAL;
  }

  return prv_wifi_ret(sh, pbl_net_wifi_set_power_save(enable));
}

static int prv_cmd_wifi_listen(const struct pbl_shell *sh, size_t argc, char **argv) {
  unsigned long beacons;

  if (pbl_shell_strtoul(argv[1], &beacons) != 0 || beacons > UINT16_MAX) {
    pbl_shell_error(sh, "a number of beacons, 0 for the default");
    return -EINVAL;
  }

  return prv_wifi_ret(sh, pbl_net_wifi_set_listen_interval((uint16_t)beacons));
}

static int prv_cmd_wifi_disconnect(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_wifi_ret(sh, pbl_net_wifi_disconnect());
}

static const struct pbl_shell_cmd sub_net_wifi[] = {
  PBL_SHELL_CMD_ARG(start, nullptr, "Start the station", prv_cmd_wifi_start, 1, 0),
  PBL_SHELL_CMD_ARG(stop, nullptr, "Stop the station", prv_cmd_wifi_stop, 1, 0),
  PBL_SHELL_CMD_ARG(scan, nullptr, "Scan for networks", prv_cmd_wifi_scan, 1, 0),
  PBL_SHELL_CMD_ARG(connect, nullptr, "Join a network: <name> [passphrase]", prv_cmd_wifi_connect,
                    2, 1),
  PBL_SHELL_CMD_ARG(disconnect, nullptr, "Leave the network", prv_cmd_wifi_disconnect, 1, 0),
  PBL_SHELL_CMD_ARG(ps, nullptr, "Let the radio sleep between beacons: <on|off>", prv_cmd_wifi_ps,
                    2, 0),
  PBL_SHELL_CMD_ARG(listen, nullptr, "Wake every that many beacons in power save: <beacons>",
                    prv_cmd_wifi_listen, 2, 0),
  PBL_SHELL_SUBCMD_SET_END,
};
#endif

static const struct pbl_shell_cmd sub_net_ipv4[] = {
  PBL_SHELL_CMD_ARG(set, nullptr,
                    "Set the address: [interface] <address>/<prefix length> [gateway]",
                    prv_cmd_ipv4_set, 2, 2),
  PBL_SHELL_CMD_ARG(clear, nullptr, "Clear the address, back to a link-local one: [interface]",
                    prv_cmd_ipv4_clear, 1, 1),
  PBL_SHELL_CMD_ARG(dhcp, nullptr, "Take the address from DHCP: [interface]", prv_cmd_ipv4_dhcp, 1,
                    1),
  PBL_SHELL_SUBCMD_SET_END,
};

static const struct pbl_shell_cmd sub_net_if[] = {
  PBL_SHELL_CMD_ARG(metric, nullptr, "Set the metric: <interface> <metric>", prv_cmd_if_metric, 3,
                    0),
  PBL_SHELL_SUBCMD_SET_END,
};

static const struct pbl_shell_cmd sub_net[] = {
  PBL_SHELL_CMD_ARG(if, sub_net_if, "Show the interfaces", prv_cmd_if, 1, 0),
  PBL_SHELL_CMD_ARG(ipv4, sub_net_ipv4, "Show the IPv4 address: [interface]", prv_cmd_ipv4, 1, 1),
  PBL_SHELL_CMD_ARG(ipv6, nullptr, "Show the IPv6 addresses: [interface]", prv_cmd_ipv6, 1, 1),
  PBL_SHELL_CMD_ARG(dns, nullptr, "Show the DNS servers", prv_cmd_dns, 1, 0),
  PBL_SHELL_CMD_ARG(resolve, nullptr, "Resolve a name: <name>", prv_cmd_resolve, 2, 0),
#ifdef CONFIG_NET_SNTP
  PBL_SHELL_CMD_ARG(sntp, nullptr, "Ask an NTP server for the time: <server> [set]", prv_cmd_sntp,
                    2, 1),
#endif
#ifdef CONFIG_NET_HTTP
  PBL_SHELL_CMD_ARG(http, nullptr, "Get a page: <url>", prv_cmd_http, 2, 0),
#endif
#ifdef CONFIG_NET_WIFI
  PBL_SHELL_CMD(wifi, sub_net_wifi, "Wi-Fi station", nullptr),
#endif
  PBL_SHELL_CMD_ARG(stats, nullptr, "Show the counters: [interface]", prv_cmd_stats, 1, 1),
  PBL_SHELL_CMD_ARG(ping, nullptr, "Send echo requests: <address> [count]", prv_cmd_ping, 2, 1),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(net, sub_net, "Network", nullptr);
