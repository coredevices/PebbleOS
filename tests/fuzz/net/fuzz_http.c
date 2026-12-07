/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/net/dns.h>
#include <pbl/net/http.h>
#include <pbl/net/socket.h>

// The HTTP client and server on whatever comes: the first byte picks the side, HEAD for the client,
// and how many bytes each receive gives; the rest is the response to a request, or the request to
// serve. What either side sends must be HTTP, and what it hands on within what came.

// A finding: what failed, then a crash for the fuzzer to keep the input
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
      abort();                                                                 \
    }                                                                          \
  } while (0)

static const uint8_t *s_in;
static size_t s_in_len;
static size_t s_chunk;
static char s_out[16384];
static size_t s_out_len;
static bool s_accepted;

[[noreturn]] void pbl_panic_bare_at(const char *filename, int line) {
  abort();
}

uint64_t pbl_uptime_ticks(void) {
  return 0U;
}

pbl_tick_t pbl_ms_to_ticks(uint32_t ms) {
  return ms;
}

int pbl_net_resolve(const char *name, enum pbl_net_family family, struct pbl_net_sockaddr *addrs,
                    size_t max, pbl_timeout_t timeout) {
  return -ENOENT;
}

int pbl_net_socket(enum pbl_net_family family, enum pbl_net_sock_type type) {
  return 3;
}

int pbl_net_connect(int s, const struct pbl_net_sockaddr *addr, pbl_timeout_t timeout) {
  return 0;
}

int pbl_net_accept(int s, struct pbl_net_sockaddr *from, pbl_timeout_t timeout) {
  if (s_accepted) {
    return -EAGAIN;
  }
  s_accepted = true;

  return 3;
}

int pbl_net_send(int s, const void *data, size_t len, pbl_timeout_t timeout) {
  size_t n = len < sizeof(s_out) - s_out_len ? len : sizeof(s_out) - s_out_len;

  memcpy(&s_out[s_out_len], data, n);
  s_out_len += n;

  return (int)len;
}

// The input in pieces, then the end of the stream
int pbl_net_recv(int s, void *buf, size_t len, pbl_timeout_t timeout) {
  size_t n = len < s_chunk ? len : s_chunk;

  n = n < s_in_len ? n : s_in_len;
  memcpy(buf, s_in, n);
  s_in += n;
  s_in_len -= n;

  return (int)n;
}

int pbl_net_shutdown(int s) {
  return 0;
}

int pbl_net_close(int s) {
  return 0;
}

static size_t s_body;

// Field values come trimmed, and without what would end a line
static int prv_on_header(const char *name, const char *value, void *user) {
  size_t len = strlen(value);

  CHECK(name[0] != '\0' && strpbrk(name, " \t:\r\n") == nullptr);
  CHECK(strpbrk(value, "\r\n") == nullptr);
  CHECK(len == 0U || (value[0] != ' ' && value[len - 1U] != ' '));

  return 0;
}

static int prv_on_body(const void *data, size_t len, void *user) {
  CHECK(len > 0U);
  s_body += len;

  return 0;
}

static void prv_client(size_t size, bool head) {
  struct pbl_net_http_response resp = {.on_header = prv_on_header, .on_body = prv_on_body};
  int ret;

  s_body = 0U;
  ret = pbl_net_http_request(
      &(struct pbl_net_http_request){.method = head ? "HEAD" : "GET", .url = "http://192.0.2.1/"},
      &resp, PBL_FOREVER);

  CHECK(ret == 0 || ret == -EPROTO || ret == -EMSGSIZE);
  CHECK(s_body <= size);
  CHECK(!head || s_body == 0U);
  if (ret == 0) {
    CHECK(resp.status >= 100 && resp.status <= 999 && resp.status != 101);
  }
  CHECK(strncmp(s_out, head ? "HEAD / HTTP/1.1\r\n" : "GET / HTTP/1.1\r\n", head ? 17U : 16U) == 0);
}

static int prv_handler(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req,
                       void *user) {
  const char *host = pbl_net_http_get_header(c, "Host");
  uint8_t buf[64];
  char path[64];
  size_t total = 0U;
  int ret;

  CHECK(req->path[0] == '/' && strpbrk(req->path, "? \r\n") == nullptr);
  CHECK(strpbrk(req->query, " \r\n") == nullptr);
  CHECK(host == nullptr || strpbrk(host, "\r\n") == nullptr);
  CHECK(pbl_net_http_get_header(c, "Content-Type") != nullptr || req->content_type[0] == '\0');

  (void)snprintf(path, sizeof(path), "%s", req->path);
  if (pbl_net_http_unescape(path) == 0) {
    CHECK(strlen(path) <= strlen(req->path));
  }

  while ((ret = pbl_net_http_read(c, buf, sizeof(buf))) > 0) {
    CHECK((size_t)ret <= sizeof(buf));
    total += (size_t)ret;
  }
  CHECK(ret == 0 || ret == -EPROTO);
  CHECK(total <= req->content_length);

  if (ret != 0) {
    return ret;
  }

  // A query asks for a body without its length
  if (req->query[0] == '\0') {
    return pbl_net_http_respond(c, 200, "text/plain", buf, 0U);
  }
  ret = pbl_net_http_respond_start(c, 200, "text/plain", PBL_NET_HTTP_UNKNOWN_LEN);

  return ret != 0 ? ret : pbl_net_http_write(c, req->query, strlen(req->query));
}

static void prv_server(void) {
  const struct pbl_net_http_server srv = {.handler = prv_handler};
  int ret;

  s_accepted = false;
  ret = pbl_net_http_serve(0, &srv, PBL_NO_WAIT);

  CHECK(ret == 0 || ret == -EPROTO);
  // Answered unless the request ended before its fields did
  CHECK(s_out_len == 0U || strncmp(s_out, "HTTP/1.1 ", 9U) == 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1U) {
    return 0;
  }

  s_chunk = 1U + (data[0] >> 2);
  s_in = &data[1];
  s_in_len = size - 1U;
  s_out_len = 0U;
  memset(s_out, 0, sizeof(s_out));

  if ((data[0] & 1U) == 0U) {
    prv_client(size - 1U, (data[0] & 2U) != 0U);
  } else {
    prv_server();
  }

  return 0;
}
