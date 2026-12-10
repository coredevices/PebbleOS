/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bsd.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/uart/posix.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/net/dns.h>
#include <pbl/net/http.h>
#include <pbl/net/mdns.h>
#include <pbl/net/mqtt.h>
#include <pbl/net/net.h>
#include <pbl/net/ppp.h>
#include <pbl/net/sntp.h>
#include <pbl/net/socket.h>
#include <pbl/net/tls.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#define POLL_MS    100U
#define MAX_ADDRS  8U
#define ECHO_PORT  7U
#define TLS_PORT   4433U
#define HTTP_PORT  8080U
#define HTTPS_PORT 8443U
#define BODY_LEN   16384U
#define PEM_LEN    4096U

// Interfaces: the first has 192.0.2.2/24, and its addresses are printed whenever they change.
// Each event of another is printed with what the interface then has: "net: ifN up|down ipv4
// A.B.C.D/LEN ipv6 ADDR...". "ipv4 IF A.B.C.D/LEN [GATEWAY]" configures an interface, "dhcp IF"
// takes its configuration from DHCP, "metric IF METRIC" sets its metric, "whoami" answers with
// the interface the datagram came on, and "send BIND SCOPE ADDRESS PORT" sends a datagram from a
// socket of its own, kept to interface BIND unless 0, to ADDRESS by interface SCOPE unless 0, and
// answers with the result. "ping ADDRESS" sends an echo request, and prints "net: ping RESULT"
// once it ends. "ppp start [USER PASSWORD]" starts the PPP link on the general purpose port, and
// "ppp stop" ends it.
//
// Services for the tests: UDP and TCP echo on port 7 over both families, and commands as
// datagrams to port 7: "connect PORT" opens a TCP connection back to the sender, which sends a
// greeting and closes; "dhcp" configures IPv4 with DHCP; "resolve NAME 4|6" answers with the
// addresses of the name, or the error; "dns" takes the sender as DNS server; "sntp" asks the
// sender's NTP server for the time, and answers with the error, the time in milliseconds since 1970
// and the round trip, and sets the wall clock from it. "keepalive IDLE INTERVAL COUNT" sets the
// keepalive of the TCP echo listeners, for the connections they accept next, all 0 for none, and
// answers with the result. "stats" answers with the counters of the interface. "join GROUP" and
// "leave GROUP" have the echo socket of the group's family join or leave it, and "mcast GROUP PORT
// TEXT" sends TEXT to the group from it; each answers with the result. "mdns HOST" starts the
// Multicast DNS responder as HOST, advertising the HTTP server, and "mdnshost" answers with the
// host name it has.
//
// TLS: "tlsput ca|cert|key PEM" appends to the trusted CAs, the own certificate or its key, and
// "tlsclear" empties them. "tls PORT NAME" connects back to the sender's PORT over TLS, checking
// that the server is NAME, sends a greeting and echoes one message, and answers with the result.
// Port 4433 takes TLS sessions, echoing until the peer closes, and prints how each went.
//
// HTTP: "http METHOD URL [BODY]" makes a request, and answers with the result, the status, the
// length and FNV-1a hash of the body and the Location field. A BODY of "@BYTES" is a pattern given
// in pieces, in chunks with "@BYTES,chunks". Ports 8080 (HTTP) and 8443 (HTTPS, with the own
// certificate) serve "/" (GET, HEAD), "/echo" (POST, the body back), "/big?BYTES" (GET, a
// pattern), "/chunks?BYTES" (the pattern without its length), "/header" (the X-Echo field back),
// "/moved" (a redirection), "/unescape?TEXT" (the query decoded), "/slow" (answers past the server
// timeout) and "/refused" (a response with a field that cannot be sent), and print how each
// connection went.
//
// MQTT: "mqttconn tcp|tls HOST PORT KEEPALIVE CLEAN ID [USER PASS]" connects a client, with
// "gone" as its will to "will/ID", and answers with the result and whether the broker had a
// session. "mqttsub QOS FILTER", "mqttunsub FILTER" and "mqttpub QOS RETAIN TOPIC PAYLOAD" answer
// with the result, and "mqttdisc" disconnects. Messages are printed with their topic, quality of
// service and retain flag; those saying "echo" are published back to "echo/reply" from the
// callback. Errors taking in what comes are printed too.

enum kind {
  KIND_NONE,
  KIND_UDP,
  KIND_LISTENER,
  KIND_STREAM,
  KIND_TLS_LISTENER,
  KIND_HTTP_LISTENER,
  KIND_HTTPS_LISTENER,
};

// Credentials, as PEM: each one NUL-terminated, and its length counting the NUL
static struct {
  char pem[PEM_LEN];
  size_t len;
} s_pems[3];

enum {
  PEM_CA,
  PEM_CERT,
  PEM_KEY,
};

static const struct pbl_net_ipv4_config s_cfg = {
  .addr = {{192, 0, 2, 2}},
  .prefix_len = 24,
  .gateway = {{192, 0, 2, 1}},
};

// What each socket waited for is
static uint8_t s_kinds[CONFIG_NET_SOCKETS];
// The UDP echo sockets, IPv4 and IPv6
static int s_echo[2];
static uint8_t s_buf[2048];

static void prv_print_ipv6(const struct pbl_net_ipv6_addr *addrs, size_t n) {
  printf("net: ipv6");
  for (size_t i = 0U; i < n; i++) {
    for (size_t j = 0U; j < sizeof(addrs[i].b); j += 2U) {
      printf("%s%x", j == 0U ? " " : ":", pbl_get_be16(&addrs[i].b[j]));
    }
  }
  printf("\n");
}

// The events of the interfaces after the first, each with what the interface has
static void prv_event(int ifindex, uint32_t events, void *arg) {
  struct pbl_net_ipv6_addr addrs[MAX_ADDRS];
  struct pbl_net_ipv4_config cfg = {0};
  struct pbl_net_if_info info;
  size_t n;

  if (ifindex == 1 || pbl_net_if_get_info(ifindex, &info) != 0) {
    return;
  }

  (void)pbl_net_get_ipv4(ifindex, &cfg);
  n = pbl_net_get_ipv6(ifindex, addrs, MAX_ADDRS);
  printf("net: if%d %s ipv4 %u.%u.%u.%u/%u ipv6", ifindex, info.link_up ? "up" : "down",
         cfg.addr.b[0], cfg.addr.b[1], cfg.addr.b[2], cfg.addr.b[3], cfg.prefix_len);
  for (size_t i = 0U; i < n; i++) {
    char text[PBL_NET_IPV6_STR_LEN];

    pbl_net_ipv6_to_str(&addrs[i], text);
    printf(" %s", text);
  }
  printf("\n");
}

static struct pbl_net_event_sub s_sub = {.cb = prv_event};

// "ipv4 IF A.B.C.D/LEN [GATEWAY]"
static int prv_set_ipv4(char *cmd) {
  struct pbl_net_ipv4_config cfg = {0};
  char *ifname = strtok(cmd, " ");
  char *addr = strtok(nullptr, "/");
  char *len = strtok(nullptr, " ");
  char *gw = strtok(nullptr, " ");

  if (ifname == nullptr || addr == nullptr || len == nullptr ||
      pbl_net_ipv4_from_str(addr, &cfg.addr) != 0 ||
      (gw != nullptr && pbl_net_ipv4_from_str(gw, &cfg.gateway) != 0)) {
    return -EINVAL;
  }
  cfg.prefix_len = (uint8_t)atoi(len);

  return pbl_net_set_ipv4(atoi(ifname), &cfg);
}

// "send BIND SCOPE ADDRESS PORT"
static int prv_send_from(char *cmd) {
  static const char text[] = "from the stack";
  char *bind = strtok(cmd, " ");
  char *scope = strtok(nullptr, " ");
  char *addr = strtok(nullptr, " ");
  char *port = strtok(nullptr, " ");
  struct pbl_net_sockaddr to = {0};
  int s, ret;

  if (bind == nullptr || scope == nullptr || addr == nullptr || port == nullptr) {
    return -EINVAL;
  }

  if (pbl_net_ipv4_from_str(addr, &to.ipv4) == 0) {
    to.family = PBL_NET_IPV4;
  } else if (pbl_net_ipv6_from_str(addr, &to.ipv6) == 0) {
    to.family = PBL_NET_IPV6;
  } else {
    return -EINVAL;
  }
  to.scope = (uint8_t)atoi(scope);
  to.port = (uint16_t)atoi(port);

  s = pbl_net_socket((enum pbl_net_family)to.family, PBL_NET_DGRAM);
  if (s < 0) {
    return s;
  }
  ret = pbl_net_bind_to_if(s, atoi(bind));
  if (ret == 0) {
    ret = pbl_net_sendto(s, text, sizeof(text) - 1U, &to);
  }
  (void)pbl_net_close(s);

  return ret;
}

static void prv_pinged(int result, uint32_t rtt_ms, void *arg) {
  printf("net: ping %d\n", result);
}

// "ping ADDRESS"
static int prv_ping(const char *addr) {
  struct pbl_net_ipv4_addr v4;
  struct pbl_net_ipv6_addr v6;

  if (pbl_net_ipv4_from_str(addr, &v4) == 0) {
    return pbl_net_ping_ipv4(&v4, 32U, 1000U, prv_pinged, nullptr);
  }
  if (pbl_net_ipv6_from_str(addr, &v6) == 0) {
    return pbl_net_ping_ipv6(&v6, 32U, 1000U, prv_pinged, nullptr);
  }

  return -EINVAL;
}

static void prv_reply(int s, const struct pbl_net_sockaddr *to, const char *what, int value) {
  char text[32];
  int len = snprintf(text, sizeof(text), "%s %d", what, value);

  (void)pbl_net_sendto(s, text, (size_t)len, to);
}

static int prv_ppp(char *args) {
  static char strs[2][64];
  static struct pbl_net_ppp_config cfg;
  char *save = nullptr;
  char *cmd = strtok_r(args, " ", &save);
  const char *user = strtok_r(nullptr, " ", &save);
  const char *pass = strtok_r(nullptr, " ", &save);

  if (cmd == nullptr) {
    return -EINVAL;
  }
  if (strcmp(cmd, "stop") == 0) {
    return pbl_net_ppp_stop();
  }

  (void)snprintf(strs[0], sizeof(strs[0]), "%s", user != nullptr ? user : "");
  (void)snprintf(strs[1], sizeof(strs[1]), "%s", pass != nullptr ? pass : "");
  cfg = (struct pbl_net_ppp_config){
    .uart = POSIX_SERIAL_UART,
    .user = user != nullptr ? strs[0] : nullptr,
    .password = pass != nullptr ? strs[1] : nullptr,
  };

  return pbl_net_ppp_start(&cfg);
}

static void prv_track(int s, enum kind kind) {
  s_kinds[s] = (uint8_t)kind;
}

static enum kind prv_kind(enum pbl_net_sock_type type, uint16_t port) {
  if (type == PBL_NET_DGRAM) {
    return KIND_UDP;
  }

  switch (port) {
    case TLS_PORT:
      return KIND_TLS_LISTENER;
    case HTTP_PORT:
      return KIND_HTTP_LISTENER;
    case HTTPS_PORT:
      return KIND_HTTPS_LISTENER;
    default:
      return KIND_LISTENER;
  }
}

static int prv_open(enum pbl_net_family family, enum pbl_net_sock_type type, uint16_t port) {
  int s = pbl_net_socket(family, type);
  int ret;

  if (s < 0) {
    return s;
  }

  ret = pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = (uint8_t)family, .port = port});
  if (ret == 0 && type == PBL_NET_STREAM) {
    ret = pbl_net_listen(s, 4);
  }
  if (ret != 0) {
    return ret;
  }

  prv_track(s, prv_kind(type, port));

  return s;
}

static void prv_connect_back(const struct pbl_net_sockaddr *from, const char *cmd) {
  static const char greeting[] = "hello from the stack\n";
  struct pbl_net_sockaddr to = *from;
  int s, ret;

  to.port = (uint16_t)atoi(&cmd[8]);
  s = pbl_net_socket((enum pbl_net_family)to.family, PBL_NET_STREAM);
  if (s < 0) {
    return;
  }

  ret = pbl_net_connect(s, &to, PBL_SEC(5));
  if (ret == 0) {
    (void)pbl_net_send(s, greeting, sizeof(greeting) - 1U, PBL_SEC(5));
  }
  printf("net: connect back %d\n", ret);
  (void)pbl_net_close(s);
}

static size_t prv_format(char *out, size_t room, const struct pbl_net_sockaddr *a) {
  size_t n = 0U;

  if (a->family == PBL_NET_IPV4) {
    return (size_t)snprintf(out, room, " %u.%u.%u.%u", a->ipv4.b[0], a->ipv4.b[1], a->ipv4.b[2],
                            a->ipv4.b[3]);
  }

  for (size_t j = 0U; j < sizeof(a->ipv6.b) && n < room; j += 2U) {
    n += (size_t)snprintf(&out[n], room - n, "%s%x", j == 0U ? " " : ":",
                          pbl_get_be16(&a->ipv6.b[j]));
  }

  return n;
}

static void prv_resolve(int s, const struct pbl_net_sockaddr *from, char *cmd) {
  struct pbl_net_sockaddr addrs[4];
  char *family = strrchr(cmd, ' ');
  char reply[256];
  size_t n;
  int ret;

  if (family == nullptr || family == &cmd[7]) {
    return;
  }
  *family++ = '\0';

  ret = pbl_net_resolve(&cmd[8], family[0] == '6' ? PBL_NET_IPV6 : PBL_NET_IPV4, addrs, 4,
                        PBL_SEC(5));
  n = (size_t)snprintf(reply, sizeof(reply), "%d", ret);
  for (int i = 0; i < ret && n < sizeof(reply); i++) {
    n += prv_format(&reply[n], sizeof(reply) - n, &addrs[i]);
  }

  (void)pbl_net_sendto(s, reply, PBL_MIN(n, sizeof(reply) - 1U), from);
}

static void prv_sntp(int s, const struct pbl_net_sockaddr *from) {
  struct pbl_net_sockaddr server = *from;
  struct pbl_net_sntp_time t = {0};
  char reply[64];
  int ret, n;

  server.port = 0U;
  ret = pbl_net_sntp_query(&server, &t, PBL_SEC(5));
  if (ret == 0) {
    pbl_realtime_set((time_t)((t.utc_ms + pbl_uptime_ms() - t.uptime_ms) / 1000U));
  }
  n = snprintf(reply, sizeof(reply), "%d %" PRIu64 " %" PRIu32, ret, t.utc_ms, t.delay_ms);

  (void)pbl_net_sendto(s, reply, (size_t)n, from);
}

static void prv_tls_put(const char *arg, size_t len) {
  static const char *const names[] = {"ca ", "cert ", "key "};

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(names); i++) {
    size_t n = strlen(names[i]);

    if (len > n && memcmp(arg, names[i], n) == 0 && s_pems[i].len + len - n < PEM_LEN) {
      memcpy(&s_pems[i].pem[s_pems[i].len], &arg[n], len - n);
      s_pems[i].len += len - n;
      s_pems[i].pem[s_pems[i].len] = '\0';
    }
  }
}

static struct pbl_net_tls_creds prv_creds(void) {
  return (struct pbl_net_tls_creds){
    .ca = s_pems[PEM_CA].len > 0U ? (const uint8_t *)s_pems[PEM_CA].pem : nullptr,
    .ca_len = s_pems[PEM_CA].len + 1U,
    .cert = s_pems[PEM_CERT].len > 0U ? (const uint8_t *)s_pems[PEM_CERT].pem : nullptr,
    .cert_len = s_pems[PEM_CERT].len + 1U,
    .key = s_pems[PEM_KEY].len > 0U ? (const uint8_t *)s_pems[PEM_KEY].pem : nullptr,
    .key_len = s_pems[PEM_KEY].len + 1U,
  };
}

static void prv_tls_connect(int u, const struct pbl_net_sockaddr *from, char *cmd) {
  static const char greeting[] = "hello over tls\n";
  const struct pbl_net_tls_creds creds = prv_creds();
  struct pbl_net_sockaddr to = *from;
  char *name = strchr(&cmd[4], ' ');
  char reply[16];
  int s, ret, len;

  if (name == nullptr) {
    return;
  }
  *name++ = '\0';
  to.port = (uint16_t)atoi(&cmd[4]);

  s = pbl_net_socket((enum pbl_net_family)to.family, PBL_NET_STREAM);
  ret = s < 0 ? s : pbl_net_connect(s, &to, PBL_SEC(5));
  if (ret == 0) {
    ret = pbl_net_tls_connect(s, name, &creds, PBL_SEC(10));
  }
  if (ret == 0) {
    ret = pbl_net_tls_send(s, greeting, sizeof(greeting) - 1U, PBL_SEC(5));
  }
  if (ret > 0) {
    len = pbl_net_tls_recv(s, s_buf, sizeof(s_buf), PBL_SEC(5));
    ret = len < 0 ? len : pbl_net_tls_send(s, s_buf, (size_t)len, PBL_SEC(5));
    ret = ret < 0 ? ret : 0;
  }
  if (s >= 0) {
    (void)pbl_net_tls_close(s);
  }

  len = snprintf(reply, sizeof(reply), "%d", ret);
  (void)pbl_net_sendto(u, reply, (size_t)len, from);
}

// One session at a time, echoed until the peer closes
static void prv_tls_accept(int l) {
  const struct pbl_net_tls_creds creds = prv_creds();
  int s, ret, len = 0;

  while ((s = pbl_net_accept(l, nullptr, PBL_NO_WAIT)) >= 0) {
    ret = pbl_net_tls_accept(s, &creds, PBL_SEC(10));
    while (ret == 0 && (len = pbl_net_tls_recv(s, s_buf, sizeof(s_buf), PBL_SEC(5))) > 0) {
      for (int off = 0; ret == 0 && off < len;) {
        int n = pbl_net_tls_send(s, &s_buf[off], (size_t)(len - off), PBL_SEC(5));

        ret = n < 0 ? n : 0;
        off += n;
      }
    }
    if (ret == 0 && len < 0) {
      ret = len;
    }
    printf("net: tls accept %d\n", ret);
    (void)pbl_net_tls_close(s);
  }
}

struct prv_http_result {
  size_t len;
  uint32_t hash;
  char location[128];
};

static int prv_on_header(const char *name, const char *value, void *user) {
  struct prv_http_result *r = user;

  if (strcmp(name, "Location") == 0) {
    (void)snprintf(r->location, sizeof(r->location), "%s", value);
  }

  return 0;
}

static int prv_on_body(const void *data, size_t len, void *user) {
  struct prv_http_result *r = user;
  const uint8_t *p = data;

  for (size_t i = 0U; i < len; i++) {
    r->hash = (r->hash ^ p[i]) * 16777619U;
  }
  r->len += len;

  return 0;
}

struct prv_http_upload {
  size_t off;
  size_t len;
};

static int prv_on_send(void *buf, size_t len, void *user) {
  struct prv_http_upload *up = user;
  uint8_t *p = buf;

  len = PBL_MIN(len, up->len - up->off);
  for (size_t i = 0U; i < len; i++) {
    p[i] = (uint8_t)((up->off + i) % 251U);
  }
  up->off += len;

  return (int)len;
}

static void prv_http(int u, const struct pbl_net_sockaddr *from, char *cmd) {
  const struct pbl_net_tls_creds creds = prv_creds();
  struct prv_http_result r = {.hash = 2166136261U, .location = "-"};
  struct pbl_net_http_response resp = {
    .on_header = prv_on_header,
    .on_body = prv_on_body,
    .user = &r,
  };
  struct pbl_net_http_request req = {.tls = creds.ca != nullptr ? &creds : nullptr};
  struct prv_http_upload up = {0};
  char reply[200];
  char *url, *body;
  int ret, len;

  req.method = &cmd[5];
  url = strchr(req.method, ' ');
  if (url == nullptr) {
    return;
  }
  *url++ = '\0';
  req.url = url;
  body = strchr(url, ' ');
  if (body != nullptr) {
    *body++ = '\0';
    req.content_type = "text/plain";
    if (body[0] == '@') {
      up.len = (size_t)strtoul(&body[1], &body, 10);
      req.on_send = prv_on_send;
      req.user = &up;
      req.body_len = body[0] == ',' ? 0U : up.len;
    } else {
      req.body = body;
      req.body_len = strlen(body);
    }
  }

  ret = pbl_net_http_request(&req, &resp, PBL_SEC(10));
  len = snprintf(reply, sizeof(reply), "%d %d %zu %08" PRIx32 " %s", ret, resp.status, r.len,
                 r.hash, r.location);
  (void)pbl_net_sendto(u, reply, (size_t)len, from);
}

static int prv_http_handler(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req,
                            void *user) {
  static const char hello[] = "hello over http\n";
  static uint8_t body[BODY_LEN];
  size_t len = 0U;
  int ret;

  if (strcmp(req->path, "/") == 0) {
    if (strcmp(req->method, "GET") != 0 && strcmp(req->method, "HEAD") != 0) {
      return -EOPNOTSUPP;
    }
    return pbl_net_http_respond(c, 200, "text/plain", hello, sizeof(hello) - 1U);
  }

  if (strcmp(req->path, "/echo") == 0) {
    if (strcmp(req->method, "POST") != 0) {
      return -EOPNOTSUPP;
    }
    if (req->content_length > sizeof(body)) {
      return pbl_net_http_respond(c, 413, nullptr, nullptr, 0U);
    }
    while ((ret = pbl_net_http_read(c, &body[len], sizeof(body) - len)) > 0) {
      len += (size_t)ret;
    }
    if (ret < 0) {
      return ret;
    }
    return pbl_net_http_respond(c, 200, req->content_type[0] != '\0' ? req->content_type : nullptr,
                                body, len);
  }

  // The body sent back as it comes, the response started before any of it is read
  if (strcmp(req->path, "/stream") == 0) {
    ret = pbl_net_http_respond_start(c, 200, nullptr, req->content_length);
    while (ret == 0 && (ret = pbl_net_http_read(c, body, sizeof(body))) > 0) {
      ret = pbl_net_http_write(c, body, (size_t)ret);
    }
    return ret;
  }

  if (strcmp(req->path, "/none") == 0) {
    ret = pbl_net_http_respond(c, 204, nullptr, hello, 1U);
    return ret != -EINVAL ? -EIO : pbl_net_http_respond(c, 204, nullptr, nullptr, 0U);
  }

  if (strcmp(req->path, "/chunks") == 0) {
    size_t total = (size_t)strtoul(req->query, nullptr, 10);

    ret = pbl_net_http_respond_start(c, 200, "application/octet-stream", PBL_NET_HTTP_UNKNOWN_LEN);
    for (size_t off = 0U; ret == 0 && off < total; off += len) {
      len = PBL_MIN(total - off, 1000U);
      for (size_t i = 0U; i < len; i++) {
        body[i] = (uint8_t)((off + i) % 251U);
      }
      ret = pbl_net_http_write(c, body, len);
    }
    return ret;
  }

  if (strcmp(req->path, "/header") == 0) {
    const char *echo = pbl_net_http_get_header(c, "x-echo");
    const struct pbl_net_http_header seen = {"X-Seen", echo};

    if (echo == nullptr) {
      return -EINVAL;
    }
    pbl_net_http_set_headers(c, &seen, 1U);
    return pbl_net_http_respond(c, 200, "text/plain", echo, strlen(echo));
  }

  if (strcmp(req->path, "/slow") == 0) {
    pbl_sleep_ms(CONFIG_NET_HTTP_SERVER_TIMEOUT_MS + 1000U);
    return pbl_net_http_respond(c, 200, "text/plain", hello, sizeof(hello) - 1U);
  }

  if (strcmp(req->path, "/refused") == 0) {
    const struct pbl_net_http_header bad = {"X Bad", "value"};

    pbl_net_http_set_headers(c, &bad, 1U);
    return pbl_net_http_respond(c, 200, nullptr, nullptr, 0U);
  }

  if (strcmp(req->path, "/moved") == 0) {
    static const struct pbl_net_http_header location = {"Location", "/"};

    pbl_net_http_set_headers(c, &location, 1U);
    return pbl_net_http_respond(c, 302, nullptr, nullptr, 0U);
  }

  if (strcmp(req->path, "/unescape") == 0) {
    char text[64];

    (void)snprintf(text, sizeof(text), "%s", req->query);
    if (pbl_net_http_unescape(text) != 0) {
      return -EINVAL;
    }
    return pbl_net_http_respond(c, 200, "text/plain", text, strlen(text));
  }

  if (strcmp(req->path, "/big") == 0) {
    size_t total = (size_t)strtoul(req->query, nullptr, 10);

    ret = pbl_net_http_respond_start(c, 200, "application/octet-stream", total);
    for (size_t off = 0U; ret == 0 && off < total; off += len) {
      len = PBL_MIN(total - off, sizeof(body));
      for (size_t i = 0U; i < len; i++) {
        body[i] = (uint8_t)((off + i) % 251U);
      }
      ret = pbl_net_http_write(c, body, len);
    }
    return ret;
  }

  return -ENOENT;
}

static void prv_http_serve(int l, bool tls) {
  const struct pbl_net_tls_creds creds = prv_creds();
  const struct pbl_net_http_server srv = {
    .handler = prv_http_handler,
    .tls = tls ? &creds : nullptr,
  };
  int ret;

  while ((ret = pbl_net_http_serve(l, &srv, PBL_NO_WAIT)) != -EAGAIN) {
    printf("net: http serve %d\n", ret);
  }
}

static void prv_keepalive(int u, const struct pbl_net_sockaddr *from, const char *cmd) {
  unsigned int idle, interval, count;
  struct pbl_net_keepalive ka;
  int ret = -EINVAL;

  if (sscanf(cmd, "keepalive %u %u %u", &idle, &interval, &count) == 3) {
    ka = (struct pbl_net_keepalive){
      .idle_s = (uint16_t)idle,
      .interval_s = (uint16_t)interval,
      .count = (uint8_t)count,
    };
    ret = 0;
    for (int i = 0; i < CONFIG_NET_SOCKETS && ret == 0; i++) {
      if (s_kinds[i] == KIND_LISTENER) {
        ret = pbl_net_set_keepalive(i, idle != 0U ? &ka : nullptr);
      }
    }
  }

  (void)snprintf((char *)s_buf, sizeof(s_buf), "%d", ret);
  (void)pbl_net_sendto(u, s_buf, strlen((char *)s_buf), from);
}

static void prv_group(int s, const struct pbl_net_sockaddr *from, char *cmd) {
  struct pbl_net_sockaddr g = {0};
  char *op = strtok(cmd, " ");
  char *addr = strtok(nullptr, " ");
  char *port = strtok(nullptr, " ");
  char *text = strtok(nullptr, "");
  int u = -1;
  int ret = -EINVAL;

  if (addr != nullptr && pbl_net_ipv4_from_str(addr, &g.ipv4) == 0) {
    g.family = PBL_NET_IPV4;
    u = s_echo[0];
  } else if (addr != nullptr && pbl_net_ipv6_from_str(addr, &g.ipv6) == 0) {
    g.family = PBL_NET_IPV6;
    u = s_echo[1];
  }

  if (u < 0) {
    // Not a group address
  } else if (strcmp(op, "join") == 0) {
    ret = pbl_net_join(u, &g);
  } else if (strcmp(op, "leave") == 0) {
    ret = pbl_net_leave(u, &g);
  } else if (port != nullptr && text != nullptr) {
    g.port = (uint16_t)atoi(port);
    ret = pbl_net_sendto(u, text, strlen(text), &g);
  }

  (void)snprintf((char *)s_buf, sizeof(s_buf), "%d", ret);
  (void)pbl_net_sendto(s, s_buf, strlen((char *)s_buf), from);
}

static void prv_mdns(int s, const struct pbl_net_sockaddr *from, const char *cmd) {
  static const char *const txt[] = {"path=/"};
  static const struct pbl_net_mdns_service http = {
    .instance = "PebbleOS test",
    .type = "_http._tcp",
    .port = HTTP_PORT,
    .txt = txt,
    .n_txt = 1U,
  };
  int ret;

  if (strcmp(cmd, "mdnshost") == 0) {
    ret = pbl_net_mdns_get_host((char *)s_buf, sizeof(s_buf));
    if (ret != 0) {
      (void)snprintf((char *)s_buf, sizeof(s_buf), "%d", ret);
    }
  } else {
    ret = pbl_net_mdns_start(1, &cmd[5]);
    if (ret == 0) {
      ret = pbl_net_mdns_add_service(&http);
    }
    (void)snprintf((char *)s_buf, sizeof(s_buf), "%d", ret);
  }

  (void)pbl_net_sendto(s, s_buf, strlen((char *)s_buf), from);
}

static struct pbl_net_mqtt *s_mqtt;
static int s_mqtt_err;
static char s_mqtt_strs[5][64];

static void prv_mqtt_message(const struct pbl_net_mqtt_message *msg, void *user) {
  static const char reply[] = "echoed";

  printf("net: mqtt %s %u %u %.*s\n", msg->topic, msg->qos, msg->retain ? 1U : 0U,
         (int)(msg->len < 64U ? msg->len : 64U), (const char *)msg->payload);
  if (msg->len == 4U && memcmp(msg->payload, "echo", 4) == 0) {
    (void)pbl_net_mqtt_publish(s_mqtt,
                               &(struct pbl_net_mqtt_message){
                                 .topic = "echo/reply",
                                 .payload = reply,
                                 .len = sizeof(reply) - 1U,
                               },
                               PBL_NO_WAIT);
  }
}

static int prv_mqtt_connect(char *args, bool *session) {
  static struct pbl_net_mqtt_message will = {.payload = "gone", .len = 4U, .qos = 1U};
  static struct pbl_net_tls_creds creds;
  static struct pbl_net_mqtt_config cfg;
  char *mode = strtok(args, " ");
  char *host = strtok(nullptr, " ");
  char *port = strtok(nullptr, " ");
  char *ka = strtok(nullptr, " ");
  char *clean = strtok(nullptr, " ");
  char *id = strtok(nullptr, " ");
  char *user = strtok(nullptr, " ");
  char *pass = strtok(nullptr, " ");

  if (s_mqtt != nullptr || id == nullptr) {
    return -EINVAL;
  }

  (void)snprintf(s_mqtt_strs[0], sizeof(s_mqtt_strs[0]), "%s", host);
  (void)snprintf(s_mqtt_strs[1], sizeof(s_mqtt_strs[1]), "%s", id);
  (void)snprintf(s_mqtt_strs[2], sizeof(s_mqtt_strs[2]), "will/%s", id);
  (void)snprintf(s_mqtt_strs[3], sizeof(s_mqtt_strs[3]), "%s", user != nullptr ? user : "");
  (void)snprintf(s_mqtt_strs[4], sizeof(s_mqtt_strs[4]), "%s", pass != nullptr ? pass : "");
  will.topic = s_mqtt_strs[2];
  creds = prv_creds();
  cfg = (struct pbl_net_mqtt_config){
    .host = s_mqtt_strs[0],
    .port = (uint16_t)atoi(port),
    .tls = strcmp(mode, "tls") == 0 ? &creds : nullptr,
    .client_id = s_mqtt_strs[1],
    .username = user != nullptr ? s_mqtt_strs[3] : nullptr,
    .password = pass != nullptr ? s_mqtt_strs[4] : nullptr,
    .keep_alive = (uint16_t)atoi(ka),
    .clean_session = atoi(clean) != 0,
    .will = &will,
    .on_message = prv_mqtt_message,
  };
  s_mqtt_err = 0;

  return pbl_net_mqtt_connect(&cfg, &s_mqtt, session, PBL_SEC(10));
}

static void prv_mqtt(int s, const struct pbl_net_sockaddr *from, char *cmd) {
  bool session = false;
  int ret = -ENOTCONN;

  if (strncmp(cmd, "mqttconn ", 9) == 0) {
    ret = prv_mqtt_connect(&cmd[9], &session);
  } else if (s_mqtt == nullptr) {
    // Not connected
  } else if (strncmp(cmd, "mqttsub ", 8) == 0 && strlen(cmd) > 10U) {
    ret = pbl_net_mqtt_subscribe(s_mqtt, &cmd[10], (uint8_t)(cmd[8] - '0'), PBL_SEC(5));
  } else if (strncmp(cmd, "mqttunsub ", 10) == 0) {
    ret = pbl_net_mqtt_unsubscribe(s_mqtt, &cmd[10], PBL_SEC(5));
  } else if (strncmp(cmd, "mqttpub ", 8) == 0) {
    char *qos = strtok(&cmd[8], " ");
    char *retain = strtok(nullptr, " ");
    char *topic = strtok(nullptr, " ");
    char *payload = strtok(nullptr, "");

    ret = -EINVAL;
    if (topic != nullptr) {
      ret = pbl_net_mqtt_publish(s_mqtt,
                                 &(struct pbl_net_mqtt_message){
                                   .topic = topic,
                                   .payload = payload != nullptr ? payload : "",
                                   .len = payload != nullptr ? strlen(payload) : 0U,
                                   .qos = (uint8_t)atoi(qos),
                                   .retain = atoi(retain) != 0,
                                 },
                                 PBL_SEC(5));
    }
  } else if (strcmp(cmd, "mqttdisc") == 0) {
    ret = pbl_net_mqtt_disconnect(s_mqtt);
    s_mqtt = nullptr;
  }

  (void)snprintf((char *)s_buf, sizeof(s_buf), "%d %d", ret, session ? 1 : 0);
  (void)pbl_net_sendto(s, s_buf, strlen((char *)s_buf), from);
}

static void prv_mqtt_process(void) {
  int ret;

  if (s_mqtt == nullptr) {
    return;
  }

  // Each error once, not that it stays unconnected
  ret = pbl_net_mqtt_process(s_mqtt, PBL_NO_WAIT);
  if (ret < 0 && ret != s_mqtt_err) {
    printf("net: mqtt process %d\n", ret);
  }
  s_mqtt_err = ret == -EMSGSIZE ? 0 : (ret < 0 ? ret : s_mqtt_err);
}

static void prv_udp(int s) {
  struct pbl_net_sockaddr from;
  int len;

  while ((len = pbl_net_recvfrom(s, s_buf, sizeof(s_buf) - 1U, &from, PBL_NO_WAIT)) >= 0) {
    s_buf[len] = '\0';
    if (len > 8 && memcmp(s_buf, "connect ", 8) == 0) {
      prv_connect_back(&from, (const char *)s_buf);
    } else if (len == 4 && memcmp(s_buf, "dhcp", 4) == 0) {
      printf("net: dhcp %d\n", pbl_net_dhcp_start(1));
    } else if (len > 5 && memcmp(s_buf, "dhcp ", 5) == 0) {
      prv_reply(s, &from, "dhcp", pbl_net_dhcp_start(atoi((const char *)&s_buf[5])));
    } else if (len > 5 && memcmp(s_buf, "ipv4 ", 5) == 0) {
      prv_reply(s, &from, "ipv4", prv_set_ipv4((char *)&s_buf[5]));
    } else if (len > 7 && memcmp(s_buf, "metric ", 7) == 0) {
      char *metric = strchr((char *)&s_buf[7], ' ');

      prv_reply(s, &from, "metric",
                metric == nullptr
                    ? -EINVAL
                    : pbl_net_if_set_metric(atoi((const char *)&s_buf[7]), (uint16_t)atoi(metric)));
    } else if (len > 4 && memcmp(s_buf, "ppp ", 4) == 0) {
      prv_reply(s, &from, "ppp", prv_ppp((char *)&s_buf[4]));
    } else if (len == 6 && memcmp(s_buf, "whoami", 6) == 0) {
      prv_reply(s, &from, "if", from.scope);
    } else if (len > 5 && memcmp(s_buf, "ping ", 5) == 0) {
      prv_reply(s, &from, "ping", prv_ping((const char *)&s_buf[5]));
    } else if (len > 5 && memcmp(s_buf, "send ", 5) == 0) {
      prv_reply(s, &from, "send", prv_send_from((char *)&s_buf[5]));
    } else if (len > 8 && memcmp(s_buf, "resolve ", 8) == 0) {
      prv_resolve(s, &from, (char *)s_buf);
    } else if (len == 4 && memcmp(s_buf, "sntp", 4) == 0) {
      prv_sntp(s, &from);
    } else if (len > 7 && memcmp(s_buf, "tlsput ", 7) == 0) {
      prv_tls_put((const char *)&s_buf[7], (size_t)len - 7U);
    } else if (len == 8 && memcmp(s_buf, "tlsclear", 8) == 0) {
      memset(s_pems, 0, sizeof(s_pems));
    } else if (len > 4 && memcmp(s_buf, "tls ", 4) == 0) {
      prv_tls_connect(s, &from, (char *)s_buf);
    } else if (len == 3 && memcmp(s_buf, "dns", 3) == 0) {
      struct pbl_net_sockaddr server = from;

      server.port = 0U;
      printf("net: dns %d\n", pbl_net_set_dns(&server, 1U));
    } else if (len == 5 && memcmp(s_buf, "stats", 5) == 0) {
      struct pbl_net_stats st;

      (void)pbl_net_get_stats(1, &st);
      len = snprintf((char *)s_buf, sizeof(s_buf), "rx_dropped %u tx_dropped %u pmtu_updates %u",
                     (unsigned int)st.rx_dropped, (unsigned int)st.tx_dropped,
                     (unsigned int)st.pmtu_updates);
      (void)pbl_net_sendto(s, s_buf, (size_t)len, &from);
    } else if (len > 10 && memcmp(s_buf, "keepalive ", 10) == 0) {
      prv_keepalive(s, &from, (const char *)s_buf);
    } else if ((len > 5 && memcmp(s_buf, "join ", 5) == 0) ||
               (len > 6 && memcmp(s_buf, "leave ", 6) == 0) ||
               (len > 6 && memcmp(s_buf, "mcast ", 6) == 0)) {
      prv_group(s, &from, (char *)s_buf);
    } else if ((len > 5 && memcmp(s_buf, "mdns ", 5) == 0) ||
               (len == 8 && memcmp(s_buf, "mdnshost", 8) == 0)) {
      prv_mdns(s, &from, (const char *)s_buf);
    } else if (len > 4 && memcmp(s_buf, "mqtt", 4) == 0) {
      prv_mqtt(s, &from, (char *)s_buf);
    } else if (len > 5 && memcmp(s_buf, "http ", 5) == 0) {
      prv_http(s, &from, (char *)s_buf);
    } else {
      (void)pbl_net_sendto(s, s_buf, (size_t)len, &from);
    }
  }
}

static void prv_accept(int s) {
  int c;

  while ((c = pbl_net_accept(s, nullptr, PBL_NO_WAIT)) >= 0) {
    prv_track(c, KIND_STREAM);
  }
}

static void prv_stream(int s) {
  int len;

  while ((len = pbl_net_recv(s, s_buf, sizeof(s_buf), PBL_NO_WAIT)) > 0) {
    for (int off = 0; off < len;) {
      int n = pbl_net_send(s, &s_buf[off], (size_t)(len - off), PBL_SEC(5));

      if (n < 0) {
        len = n;
        break;
      }
      off += n;
    }
    if (len < 0) {
      break;
    }
  }

  // The end of the stream, or an error
  if (len != -EAGAIN) {
    s_kinds[s] = KIND_NONE;
    (void)pbl_net_close(s);
  }
}

// Up until killed, printing the IPv6 addresses whenever they change
PBL_THREAD_STACK_DEFINE(s_bsd_stack, 8192);
static struct pbl_thread s_bsd;

static void prv_bsd(void *arg) {
  bsd_run();
}

int main(void) {
  static const struct pbl_thread_attr bsd_attr = {
    .name = "BSD",
    .entry = prv_bsd,
    .prio = 1,
    .privileged = true,
    .stack = s_bsd_stack,
    .stack_size = sizeof(s_bsd_stack),
  };
  struct pbl_net_ipv6_addr addrs[MAX_ADDRS];
  struct pbl_net_ipv6_addr last[MAX_ADDRS];
  struct pbl_net_ipv4_config cfg, last_cfg = {0};
  size_t n_last = SIZE_MAX;
  size_t n;
  int ret;

  ret = pbl_net_init();
  if (ret != 0) {
    printf("net: init failed (%d)\n", ret);
    return ret;
  }

  pbl_net_subscribe(&s_sub);

  ret = pbl_net_set_ipv4(1, &s_cfg);
  if (ret != 0) {
    printf("net: address failed (%d)\n", ret);
    return ret;
  }

  s_echo[0] = prv_open(PBL_NET_IPV4, PBL_NET_DGRAM, ECHO_PORT);
  s_echo[1] = prv_open(PBL_NET_IPV6, PBL_NET_DGRAM, ECHO_PORT);
  if (s_echo[0] < 0 || s_echo[1] < 0 || prv_open(PBL_NET_IPV4, PBL_NET_STREAM, ECHO_PORT) < 0 ||
      prv_open(PBL_NET_IPV6, PBL_NET_STREAM, ECHO_PORT) < 0 ||
      prv_open(PBL_NET_IPV4, PBL_NET_STREAM, TLS_PORT) < 0 ||
      prv_open(PBL_NET_IPV6, PBL_NET_STREAM, TLS_PORT) < 0 ||
      prv_open(PBL_NET_IPV4, PBL_NET_STREAM, HTTP_PORT) < 0 ||
      prv_open(PBL_NET_IPV6, PBL_NET_STREAM, HTTP_PORT) < 0 ||
      prv_open(PBL_NET_IPV4, PBL_NET_STREAM, HTTPS_PORT) < 0 ||
      prv_open(PBL_NET_IPV6, PBL_NET_STREAM, HTTPS_PORT) < 0) {
    printf("net: services failed\n");
    return -1;
  }

  ret = pbl_thread_create(&s_bsd, &bsd_attr);
  if (ret != 0) {
    printf("net: thread failed (%d)\n", ret);
    return ret;
  }

  for (;;) {
    struct pbl_net_pollfd fds[CONFIG_NET_SOCKETS];
    size_t n_fds = 0U;

    for (int i = 0; i < CONFIG_NET_SOCKETS; i++) {
      if (s_kinds[i] != KIND_NONE) {
        fds[n_fds++] = (struct pbl_net_pollfd){.fd = i, .events = PBL_NET_POLLIN};
      }
    }

    ret = pbl_net_poll(fds, n_fds, PBL_MSEC(POLL_MS));
    for (size_t i = 0U; ret > 0 && i < n_fds; i++) {
      int id = fds[i].fd;

      if (fds[i].revents == 0U) {
        continue;
      }
      switch (s_kinds[id]) {
        case KIND_UDP:
          prv_udp(id);
          break;
        case KIND_LISTENER:
          prv_accept(id);
          break;
        case KIND_STREAM:
          prv_stream(id);
          break;
        case KIND_TLS_LISTENER:
          prv_tls_accept(id);
          break;
        case KIND_HTTP_LISTENER:
          prv_http_serve(id, false);
          break;
        case KIND_HTTPS_LISTENER:
          prv_http_serve(id, true);
          break;
        default:
          break;
      }
    }

    prv_mqtt_process();

    // The IPv4 configuration whenever it changes, none as 0.0.0.0/0
    if (pbl_net_get_ipv4(1, &cfg) != 0) {
      cfg = (struct pbl_net_ipv4_config){0};
    }
    if (memcmp(&cfg, &last_cfg, sizeof(cfg)) != 0) {
      printf("net: ipv4 %u.%u.%u.%u/%u\n", cfg.addr.b[0], cfg.addr.b[1], cfg.addr.b[2],
             cfg.addr.b[3], cfg.prefix_len);
      last_cfg = cfg;
    }

    n = pbl_net_get_ipv6(1, addrs, MAX_ADDRS);
    if (n != n_last || memcmp(addrs, last, n * sizeof(addrs[0])) != 0) {
      prv_print_ipv6(addrs, n);
      memcpy(last, addrs, n * sizeof(addrs[0]));
      n_last = n;
    }
  }
}
