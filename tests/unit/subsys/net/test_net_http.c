/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#define FAKE_SOCK_TLS

#include "fake_sock.h"

#include <stdio.h>
#include <string.h>

#include <pbl/net/http.h>

#define TIMEOUT PBL_SEC(10)

static char s_hdrs[1024];
static char s_body[2048];
static size_t s_body_len;
static int s_header_err;
static int s_body_err;

static const struct pbl_net_tls_creds s_creds = {.ca = (const uint8_t *)"ca", .ca_len = 3U};

static int prv_on_header(const char *name, const char *value, void *user) {
  size_t len = strlen(s_hdrs);

  (void)snprintf(&s_hdrs[len], sizeof(s_hdrs) - len, "%s=%s\n", name, value);

  return s_header_err;
}

static int prv_on_body(const void *data, size_t len, void *user) {
  pbl_test_assert(s_body_len + len < sizeof(s_body));
  memcpy(&s_body[s_body_len], data, len);
  s_body_len += len;
  s_body[s_body_len] = '\0';

  return s_body_err;
}

static struct pbl_net_http_response s_resp;

static int prv_request(const struct pbl_net_http_request *req) {
  s_resp = (struct pbl_net_http_response){.on_header = prv_on_header, .on_body = prv_on_body};

  return pbl_net_http_request(req, &s_resp, TIMEOUT);
}

static int prv_get(const char *url) {
  return prv_request(&(struct pbl_net_http_request){.url = url});
}

PBL_TEST_SETUP(net_http) {
  fake_sock_reset();
  s_hdrs[0] = '\0';
  s_body[0] = '\0';
  s_body_len = 0U;
  s_header_err = 0;
  s_body_err = 0;
}

PBL_TEST_TEARDOWN(net_http) {
  pbl_test_assert(fake_sock_all_closed());
}

// Client

PBL_TEST(net_http, get_with_length) {
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX-A: \t v w \t\r\n\r\nhello");

  pbl_test_assert_eq(prv_get("http://192.0.2.1/index.html?q=1#frag"), 0);

  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "GET /index.html?q=1 HTTP/1.1\r\n"
                         "Host: 192.0.2.1\r\n"
                         "Connection: close\r\n"
                         "User-Agent: PebbleOS\r\n"
                         "\r\n");
  pbl_test_assert_eq(s_fake_num_connects, 1U);
  pbl_test_assert_eq(s_fake_connects[0].family, PBL_NET_IPV4);
  pbl_test_assert_eq(s_fake_connects[0].port, 80U);
  pbl_test_assert_mem_eq(s_fake_connects[0].ipv4.b, ((uint8_t[]){192, 0, 2, 1}), 4);
  pbl_test_assert_eq(s_resp.status, 200);
  pbl_test_assert_str_eq(s_hdrs, "Content-Length=5\nX-A=v w\n");
  pbl_test_assert_str_eq(s_body, "hello");
  pbl_test_assert_eq(s_fs[0].closes, 1);
  pbl_test_assert_eq(s_fake_num_resolves, 0);
}

PBL_TEST(net_http, response_byte_by_byte) {
  fake_sock_rx_split(0,
                     "HTTP/1.1 200 OK\nTransfer-Encoding: chunked\n\n"
                     "3\r\nabc\r\n1\r\nd\r\n0\r\n\r\n",
                     1U);

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "abcd");
}

PBL_TEST(net_http, chunked_body) {
  fake_sock_rx_str(0,
                   "HTTP/1.1 200 OK\r\n"
                   "Transfer-Encoding: gzip\r\n"
                   "Transfer-Encoding: , chunked , \r\n"
                   "Content-Length: 99\r\n"
                   "\r\n"
                   "5;ext=1\r\nhello\r\n"
                   "6 \r\n world\r\n"
                   "A\r\n, chunked!\r\n"
                   "0\r\nTrailer: x\r\n\r\n");

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "hello world, chunked!");
  // Trailer fields are not passed on
  pbl_test_assert(strstr(s_hdrs, "Trailer") == nullptr);
}

PBL_TEST(net_http, empty_transfer_coding_keeps_chunked) {
  fake_sock_rx_str(0,
                   "HTTP/1.1 200 OK\r\n"
                   "Transfer-Encoding: chunked\r\n"
                   "Transfer-Encoding: ,\r\n"
                   "\r\n"
                   "2\r\nok\r\n0\r\n\r\n");

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "ok");
}

PBL_TEST(net_http, body_to_close) {
  // Without a length, and with a coding other than chunked last, the body ends with the stream
  fake_sock_rx_str(0, "HTTP/1.0 200 OK\r\n\r\nall of ");
  fake_sock_rx_str(0, "it");

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "all of it");

  fake_sock_reset();
  s_body_len = 0U;
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked, gzip\r\n\r\n3\r\nabc");
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "3\r\nabc");

  fake_sock_reset();
  s_body_len = 0U;
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nTransfer-Encoding: deflate\r\n\r\nxyz");
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "xyz");

  // A stream that fails rather than ends
  fake_sock_reset();
  s_body_len = 0U;
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\nxyz");
  s_fs[0].rx_end = -ECONNRESET;
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ECONNRESET);
  pbl_test_assert_str_eq(s_body, "xyz");
}

PBL_TEST(net_http, no_body) {
  static const char *const resps[] = {
    "HTTP/1.1 204 No Content\r\nContent-Length: 10\r\n\r\n",
    "HTTP/1.1 304 Not Modified\r\nTransfer-Encoding: chunked\r\n\r\n",
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(resps); i++) {
    fake_sock_reset();
    fake_sock_rx_str(0, resps[i]);
    pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
    pbl_test_assert_eq(s_body_len, 0U);
  }

  // Nor for HEAD, whatever its fields say
  fake_sock_reset();
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n");
  pbl_test_assert_eq(
      prv_request(&(struct pbl_net_http_request){.method = "HEAD", .url = "http://192.0.2.1/"}), 0);
  pbl_test_assert_eq(s_resp.status, 200);
  pbl_test_assert(strncmp(fake_sock_tx_str(0), "HEAD / HTTP/1.1\r\n", 17) == 0);
}

PBL_TEST(net_http, interim_responses_skipped) {
  fake_sock_rx_str(0,
                   "HTTP/1.1 100 Continue\r\nX-Interim: 1\r\n\r\n"
                   "HTTP/1.1 103 Early Hints\r\n\r\n"
                   "HTTP/1.1 201 Created\r\nContent-Length: 2\r\n\r\nok");

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_eq(s_resp.status, 201);
  pbl_test_assert_str_eq(s_hdrs, "Content-Length=2\n");
  pbl_test_assert_str_eq(s_body, "ok");
}

PBL_TEST(net_http, switching_protocols_refused) {
  fake_sock_rx_str(0, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: x\r\n\r\n");

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -EPROTO);
  pbl_test_assert_eq(s_resp.status, 101);
}

PBL_TEST(net_http, redirect_not_followed) {
  fake_sock_rx_str(0,
                   "HTTP/1.1 301 Moved Permanently\r\n"
                   "Location: http://192.0.2.2/\r\n"
                   "Content-Length: 0\r\n\r\n");

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_eq(s_resp.status, 301);
  pbl_test_assert_str_eq(s_hdrs, "Location=http://192.0.2.2/\nContent-Length=0\n");
  pbl_test_assert_eq(s_fake_num_connects, 1U);
}

PBL_TEST(net_http, malformed_responses) {
  static const struct {
    const char *resp;
    int ret;
  } cases[] = {
    {"", -EPROTO},
    {"HTTP/1.1 200 OK\r\n", -EPROTO},
    {"HTTP/2 200 OK\r\n\r\n", -EPROTO},
    {"ICY 200 OK\r\n\r\n", -EPROTO},
    {"HTTP/1.x 200 OK\r\n\r\n", -EPROTO},
    {"HTTP/1.1 099 Low\r\n\r\n", -EPROTO},
    {"HTTP/1.1 2x0 OK\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200OK\r\n\r\n", -EPROTO},
    {"HTTP/1.1 20\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nNoColon\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nBad Name: x\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\n: x\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nX: a\x01z\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nX: a\x7fz\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nContent-Length: 1x\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nContent-Length:\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nContent-Length: 99999999999999999999999\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab", -EPROTO},
    {"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n;x\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nabX\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nab", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\na", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n", -EPROTO},
    {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n11111111111111111\r\n", -EPROTO},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    fake_sock_reset();
    fake_sock_rx_str(0, cases[i].resp);
    pbl_test_assert_msg(prv_get("http://192.0.2.1/") == cases[i].ret, "case %zu", i);
    pbl_test_assert(fake_sock_all_closed());
  }
}

PBL_TEST(net_http, nul_in_response_line) {
  fake_sock_rx(0, "HTTP/1.1 200 OK\r\nX: a\0b\r\n\r\n", 27U);

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -EPROTO);
}

PBL_TEST(net_http, line_too_long) {
  char resp[CONFIG_NET_HTTP_LINE_LEN + 64];

  // A line that fits after earlier ones moved out of the way, then one that does not fit at all
  memset(resp, 'a', sizeof(resp));
  memcpy(resp, "HTTP/1.1 200 OK\r\nX: ", 20);
  memcpy(&resp[sizeof(resp) - 1U], "\n", 1);
  fake_sock_rx(0, resp, sizeof(resp));

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -EMSGSIZE);
}

PBL_TEST(net_http, callback_errors) {
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nX: y\r\n\r\n");
  s_header_err = -ECANCELED;
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ECANCELED);

  fake_sock_reset();
  s_header_err = 0;
  s_body_err = -EFBIG;
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nab");
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -EFBIG);
}

PBL_TEST(net_http, without_callbacks) {
  struct pbl_net_http_response resp = {0};

  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nX: y\r\nContent-Length: 2\r\n\r\nab");
  pbl_test_assert_eq(
      pbl_net_http_request(&(struct pbl_net_http_request){.url = "http://192.0.2.1/"}, &resp,
                           TIMEOUT),
      0);
  pbl_test_assert_eq(resp.status, 200);
}

PBL_TEST(net_http, url_forms) {
  static const struct {
    const char *url;
    const char *line;
    const char *host;
  } cases[] = {
    {"http://192.0.2.1", "GET / ", "Host: 192.0.2.1\r\n"},
    {"http://192.0.2.1?a=b", "GET /?a=b ", "Host: 192.0.2.1\r\n"},
    {"http://192.0.2.1#top", "GET / ", "Host: 192.0.2.1\r\n"},
    {"http://192.0.2.1:8080/x", "GET /x ", "Host: 192.0.2.1:8080\r\n"},
    {"http://192.0.2.1:443/", "GET / ", "Host: 192.0.2.1:443\r\n"},
    {"http://[2001:db8::1]/", "GET / ", "Host: [2001:db8::1]\r\n"},
    {"http://[2001:db8::1]:81/p", "GET /p ", "Host: [2001:db8::1]:81\r\n"},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    const char *tx;

    fake_sock_reset();
    fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
    pbl_test_assert_eq(prv_get(cases[i].url), 0);
    tx = fake_sock_tx_str(0);
    pbl_test_assert_msg(strncmp(tx, cases[i].line, strlen(cases[i].line)) == 0, "%s", tx);
    pbl_test_assert_msg(strstr(tx, cases[i].host) != nullptr, "%s", tx);
  }

  pbl_test_assert_eq(s_fake_connects[0].family, PBL_NET_IPV6);
  pbl_test_assert_eq(s_fake_connects[0].port, 81U);
  pbl_test_assert_eq(s_fake_connects[0].ipv6.b[15], 1U);
}

PBL_TEST(net_http, bad_urls) {
  char long_host[300];
  static const char *const urls[] = {
    "ftp://192.0.2.1/",    "http://",          "http:///x",
    "http://user@host/",   "http://host:0/",   "http://host:65536/",
    "http://host:/",       "http://host:12x/", "http://host:123456/",
    "http://[2001:db8::1", "http://[zz]/",     "http://[]/",
    "http://host x/",      "http://host/\x01", "http://host/\x7f",
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(urls); i++) {
    pbl_test_assert_msg(prv_get(urls[i]) == -EINVAL, "%s", urls[i]);
  }

  memcpy(long_host, "http://", 7);
  memset(&long_host[7], 'a', sizeof(long_host) - 8U);
  long_host[sizeof(long_host) - 1U] = '\0';
  pbl_test_assert_eq(prv_get(long_host), -EINVAL);

  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){0}), -EINVAL);
  pbl_test_assert_eq(s_fake_num_connects, 0U);
}

static int prv_on_send(void *buf, size_t len, void *user);

PBL_TEST(net_http, bad_requests) {
  static const struct pbl_net_http_header bad_name[] = {{"X Y", "v"}};
  static const struct pbl_net_http_header empty_name[] = {{"", "v"}};
  static const struct pbl_net_http_header bad_value[] = {{"X", "a\r\nInjected: 1"}};
  const struct pbl_net_http_request reqs[] = {
    {.method = "GE T", .url = "http://192.0.2.1/"},
    {.method = "", .url = "http://192.0.2.1/"},
    {.url = "http://192.0.2.1/", .content_type = "text/plain\r\n"},
    {.url = "http://192.0.2.1/", .headers = bad_name, .n_headers = 1U},
    {.url = "http://192.0.2.1/", .headers = empty_name, .n_headers = 1U},
    {.url = "http://192.0.2.1/", .headers = bad_value, .n_headers = 1U},
    {.url = "http://192.0.2.1/", .body_len = 3U},
    {.url = "http://192.0.2.1/", .body = "x", .on_send = prv_on_send},
    // HTTPS needs CAs
    {.url = "https://192.0.2.1/"},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(reqs); i++) {
    pbl_test_assert_msg(prv_request(&reqs[i]) == -EINVAL, "case %zu", i);
  }
  pbl_test_assert_eq(s_fake_num_connects, 0U);
}

PBL_TEST(net_http, post_with_body) {
  static const struct pbl_net_http_header headers[] = {
    {"User-Agent", "test/1"},
    {"X-Token", "a b\tc"},
  };

  fake_sock_rx_str(0, "HTTP/1.1 201 Created\r\nContent-Length: 0\r\n\r\n");

  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .method = "POST",
                       .url = "http://192.0.2.1/api",
                       .headers = headers,
                       .n_headers = PBL_ARRAY_SIZE(headers),
                       .content_type = "application/json",
                       .body = "{\"a\":1}",
                       .body_len = 7U,
                     }),
                     0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "POST /api HTTP/1.1\r\n"
                         "Host: 192.0.2.1\r\n"
                         "Connection: close\r\n"
                         "Content-Type: application/json\r\n"
                         "Content-Length: 7\r\n"
                         "User-Agent: test/1\r\n"
                         "X-Token: a b\tc\r\n"
                         "\r\n"
                         "{\"a\":1}");
  pbl_test_assert_eq(s_resp.status, 201);
}

PBL_TEST(net_http, empty_bodies_have_a_length) {
  static const char *const methods[] = {"POST", "PUT", "PATCH"};

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(methods); i++) {
    fake_sock_reset();
    fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
    pbl_test_assert_eq(
        prv_request(
            &(struct pbl_net_http_request){.method = methods[i], .url = "http://192.0.2.1/"}),
        0);
    pbl_test_assert(strstr(fake_sock_tx_str(0), "\r\nContent-Length: 0\r\n") != nullptr);
  }

  fake_sock_reset();
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
  pbl_test_assert_eq(
      prv_request(&(struct pbl_net_http_request){.method = "DELETE", .url = "http://192.0.2.1/"}),
      0);
  pbl_test_assert(strstr(fake_sock_tx_str(0), "Content-Length") == nullptr);
}

PBL_TEST(net_http, long_head_sent_in_pieces) {
  static char value[300];
  struct pbl_net_http_header header = {"X-Long", value};
  char expect[400];

  memset(value, 'v', sizeof(value) - 1U);
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
  s_fs[0].tx_max = 50U;

  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .url = "http://192.0.2.1/",
                       .headers = &header,
                       .n_headers = 1U
                     }),
                     0);
  (void)snprintf(expect, sizeof(expect), "\r\nX-Long: %s\r\n\r\n", value);
  pbl_test_assert(strstr(fake_sock_tx_str(0), expect) != nullptr);
}

// Pieces given by the on_send callback of the request
struct prv_pieces {
  const char *const *pieces;
  size_t n;
  size_t i;
  int err;
};

static int prv_on_send(void *buf, size_t len, void *user) {
  struct prv_pieces *p = user;
  size_t n;

  if (p->i == p->n) {
    return p->err;
  }
  n = strlen(p->pieces[p->i]);
  if (n > len) {
    return (int)n;
  }
  memcpy(buf, p->pieces[p->i++], n);

  return (int)n;
}

PBL_TEST(net_http, body_in_chunks) {
  static const char *const pieces[] = {"abc", "defghijklmnopq"};
  struct prv_pieces p = {pieces, PBL_ARRAY_SIZE(pieces)};

  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");

  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .method = "PUT",
                       .url = "http://192.0.2.1/f",
                       .on_send = prv_on_send,
                       .user = &p,
                     }),
                     0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "PUT /f HTTP/1.1\r\n"
                         "Host: 192.0.2.1\r\n"
                         "Connection: close\r\n"
                         "User-Agent: PebbleOS\r\n"
                         "Transfer-Encoding: chunked\r\n"
                         "\r\n"
                         "3\r\nabc\r\n"
                         "e\r\ndefghijklmnopq\r\n"
                         "0\r\n\r\n");
  pbl_test_assert_str_eq(s_body, "ok");
}

PBL_TEST(net_http, body_in_pieces_with_length) {
  static const char *const pieces[] = {"ab", "cde"};
  struct prv_pieces p = {pieces, PBL_ARRAY_SIZE(pieces)};

  fake_sock_rx_str(0, "HTTP/1.1 204 No Content\r\n\r\n");

  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .method = "POST",
                       .url = "http://192.0.2.1/",
                       .on_send = prv_on_send,
                       .user = &p,
                       .body_len = 5U,
                     }),
                     0);
  pbl_test_assert(strstr(fake_sock_tx_str(0), "Content-Length: 5\r\n\r\nabcde") != nullptr);
}

PBL_TEST(net_http, body_callback_errors) {
  static const char *const pieces[] = {"ab"};
  static const char *const too_big[] = {"abcd"};
  struct prv_pieces p;

  // A body shorter than its length
  p = (struct prv_pieces){pieces, 1U};
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .url = "http://192.0.2.1/",
                       .on_send = prv_on_send,
                       .user = &p,
                       .body_len = 5U
                     }),
                     -EINVAL);

  // More than there was room for
  fake_sock_reset();
  p = (struct prv_pieces){too_big, 1U};
  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .url = "http://192.0.2.1/",
                       .on_send = prv_on_send,
                       .user = &p,
                       .body_len = 3U
                     }),
                     -EINVAL);

  // Its own error, without a look at the response
  fake_sock_reset();
  p = (struct prv_pieces){pieces, 1U, 0U, -EIO};
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .url = "http://192.0.2.1/",
                       .on_send = prv_on_send,
                       .user = &p
                     }),
                     -EIO);
  pbl_test_assert_eq(s_resp.status, 0);
}

PBL_TEST(net_http, response_before_whole_body) {
  static char body[2000];
  const char *head;

  memset(body, 'x', sizeof(body));

  // The server refuses the body and resets: its response still counts
  fake_sock_rx_str(0, "HTTP/1.1 413 Content Too Large\r\nContent-Length: 0\r\n\r\n");
  s_fs[0].tx_err = -ECONNRESET;
  s_fs[0].tx_fail_at = 200U;
  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .method = "POST",
                       .url = "http://192.0.2.1/",
                       .body = body,
                       .body_len = sizeof(body)
                     }),
                     0);
  pbl_test_assert_eq(s_resp.status, 413);

  // Without a response, the error of the send
  fake_sock_reset();
  s_fs[0].tx_err = -EPIPE;
  s_fs[0].tx_fail_at = 200U;
  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .method = "POST",
                       .url = "http://192.0.2.1/",
                       .body = body,
                       .body_len = sizeof(body)
                     }),
                     -EPIPE);

  // Other errors of the send end the request
  fake_sock_reset();
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
  s_fs[0].tx_err = -ENETDOWN;
  s_fs[0].tx_fail_at = 200U;
  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .method = "POST",
                       .url = "http://192.0.2.1/",
                       .body = body,
                       .body_len = sizeof(body)
                     }),
                     -ENETDOWN);
  pbl_test_assert_eq(s_resp.status, 0);

  // Failing with a head longer than is gathered before sending
  fake_sock_reset();
  static char value[200];
  struct pbl_net_http_header header = {"X-Long", value};

  memset(value, 'v', sizeof(value) - 1U);
  s_fs[0].tx_err = -ECONNRESET;
  s_fs[0].tx_fail_at = 0U;
  pbl_test_assert_eq(prv_request(&(struct pbl_net_http_request){
                       .url = "http://192.0.2.1/",
                       .headers = &header,
                       .n_headers = 1U
                     }),
                     -ECONNRESET);

  // Failing with the head
  fake_sock_reset();
  s_fs[0].tx_err = -ECONNRESET;
  s_fs[0].tx_fail_at = 0U;
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ECONNRESET);
  head = fake_sock_tx_str(0);
  pbl_test_assert_str_eq(head, "");
}

PBL_TEST(net_http, name_resolution) {
  fake_sock_resolve(PBL_NET_IPV4, 2);
  fake_sock_resolve(PBL_NET_IPV6, 1);
  fake_sock_connect_ret(-ECONNREFUSED);
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");

  pbl_test_assert_eq(prv_get("http://example.com:8000/"), 0);

  pbl_test_assert_str_eq(s_fake_resolved, "example.com");
  pbl_test_assert_eq(s_fake_num_resolves, 2);
  // The second IPv4 address took it
  pbl_test_assert_eq(s_fake_num_connects, 2U);
  pbl_test_assert_eq(s_fake_connects[1].ipv4.b[3], 2U);
  pbl_test_assert_eq(s_fake_connects[1].port, 8000U);
  pbl_test_assert_eq(s_fs[0].closes, 2);
  pbl_test_assert(strstr(fake_sock_tx_str(0), "Host: example.com:8000\r\n") != nullptr);
}

PBL_TEST(net_http, name_falls_back_to_ipv6) {
  fake_sock_resolve(PBL_NET_IPV4, -ENOENT);
  fake_sock_resolve(PBL_NET_IPV6, 1);
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");

  pbl_test_assert_eq(prv_get("http://example.com/"), 0);
  pbl_test_assert_eq(s_fake_connects[0].family, PBL_NET_IPV6);
}

PBL_TEST(net_http, name_errors) {
  // The error of the IPv4 lookup when neither gives an address
  fake_sock_resolve(PBL_NET_IPV4, -EAGAIN);
  fake_sock_resolve(PBL_NET_IPV6, -ENOENT);
  pbl_test_assert_eq(prv_get("http://example.com/"), -EAGAIN);

  // A name that is not one
  fake_sock_reset();
  fake_sock_resolve(PBL_NET_IPV4, -EINVAL);
  pbl_test_assert_eq(prv_get("http://example.com/"), -EINVAL);
  pbl_test_assert_eq(s_fake_num_resolves, 1);

  // The error of the first address when none takes the connection
  fake_sock_reset();
  fake_sock_resolve(PBL_NET_IPV4, 1);
  fake_sock_resolve(PBL_NET_IPV6, 1);
  fake_sock_connect_ret(-ECONNREFUSED);
  fake_sock_connect_ret(-EHOSTUNREACH);
  pbl_test_assert_eq(prv_get("http://example.com/"), -ECONNREFUSED);
  pbl_test_assert_eq(s_fake_num_connects, 2U);
}

PBL_TEST(net_http, connect_errors) {
  fake_sock_connect_ret(-EAGAIN);
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ETIMEDOUT);

  fake_sock_reset();
  s_fake_socket_err = -EMFILE;
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -EMFILE);

  // The time all went to the lookup
  fake_sock_reset();
  fake_sock_resolve(PBL_NET_IPV4, 1);
  s_fake_resolve_ticks = TIMEOUT.ticks;
  pbl_test_assert_eq(prv_get("http://example.com/"), -ETIMEDOUT);
}

PBL_TEST(net_http, response_timeout) {
  s_fs[0].rx_end = -EAGAIN;

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ETIMEDOUT);
  pbl_test_assert_eq(s_fake_ticks, 1000U + TIMEOUT.ticks);
}

PBL_TEST(net_http, body_waits_each_have_the_timeout) {
  uint64_t t = s_fake_ticks;
  uint64_t step = TIMEOUT.ticks * 3U / 4U;

  fake_sock_rx_at(0, t + step, "HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\n", 38U);
  fake_sock_rx_at(0, t + 2U * step, "ab", 2U);
  fake_sock_rx_at(0, t + 3U * step, "cd", 2U);
  fake_sock_rx_at(0, t + 4U * step, "ef", 2U);

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "abcdef");

  // But the head has the time of the request in all
  fake_sock_reset();
  t = s_fake_ticks;
  fake_sock_rx_at(0, t + step, "HTTP/1.1 200 OK\r\n", 17U);
  fake_sock_rx_at(0, t + 2U * step, "\r\n", 2U);
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ETIMEDOUT);
}

PBL_TEST(net_http, chunk_waits_each_have_the_timeout) {
  uint64_t t = s_fake_ticks;
  uint64_t step = TIMEOUT.ticks * 3U / 4U;

  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n");
  fake_sock_rx_at(0, t + step, "2\r\nab\r\n", 7U);
  fake_sock_rx_at(0, t + 2U * step, "2\r\ncd\r\n", 7U);
  fake_sock_rx_at(0, t + 3U * step, "0\r\n\r\n", 5U);

  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), 0);
  pbl_test_assert_str_eq(s_body, "abcd");
}

static int prv_header_positive(const char *name, const char *value, void *user) {
  return 1;
}

PBL_TEST(net_http, only_negative_header_returns_end_it) {
  const struct pbl_net_http_request req = {.url = "http://192.0.2.1/"};
  struct pbl_net_http_response resp = {.on_header = prv_header_positive, .on_body = prv_on_body};

  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
  pbl_test_assert_eq(pbl_net_http_request(&req, &resp, TIMEOUT), 0);
  pbl_test_assert_str_eq(s_body, "ok");
}

PBL_TEST(net_http, no_time_limit) {
  struct pbl_net_http_response resp = {.on_body = prv_on_body};

  fake_sock_resolve(PBL_NET_IPV4, 2);
  fake_sock_connect_ret(-ECONNREFUSED);
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\nok");
  pbl_test_assert_eq(
      pbl_net_http_request(&(struct pbl_net_http_request){.url = "http://example.com/"}, &resp,
                           PBL_FOREVER),
      0);
  pbl_test_assert_str_eq(s_body, "ok");
}

PBL_TEST(net_http, time_runs_out_between_reads) {
  // The head comes as the time runs out: none is left to wait for the rest
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n");
  fake_sock_rx_at(0, s_fake_ticks + TIMEOUT.ticks, "X: y\r\n", 6U);
  fake_sock_rx_str(0, "\r\n");
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ETIMEDOUT);
}

static void prv_late(int s) {
  s_fake_ticks += TIMEOUT.ticks;
}

PBL_TEST(net_http, time_runs_out_between_sends) {
  s_fs[0].tx_max = 10U;
  s_fake_on_send = prv_late;
  pbl_test_assert_eq(prv_get("http://192.0.2.1/"), -ETIMEDOUT);
  pbl_test_assert_eq(s_fs[0].tx_len, 10U);
}

PBL_TEST(net_http, https) {
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");

  pbl_test_assert_eq(
      prv_request(&(struct pbl_net_http_request){.url = "https://192.0.2.1/s", .tls = &s_creds}),
      0);
  pbl_test_assert_str_eq(s_fake_tls_host, "192.0.2.1");
  pbl_test_assert_ptr_eq(s_fake_tls_creds, &s_creds);
  pbl_test_assert_eq(s_fake_connects[0].port, 443U);
  pbl_test_assert(strstr(fake_sock_tx_str(0), "Host: 192.0.2.1\r\n") != nullptr);
  pbl_test_assert_str_eq(s_body, "ok");

  fake_sock_reset();
  fake_sock_rx_str(0, "HTTP/1.1 200 OK\r\n\r\n");
  pbl_test_assert_eq(
      prv_request(&(struct pbl_net_http_request){.url = "https://192.0.2.1:80/", .tls = &s_creds}),
      0);
  pbl_test_assert(strstr(fake_sock_tx_str(0), "Host: 192.0.2.1:80\r\n") != nullptr);

  // A session that does not start ends the request
  fake_sock_reset();
  s_fake_tls_ret = -EACCES;
  pbl_test_assert_eq(
      prv_request(&(struct pbl_net_http_request){.url = "https://192.0.2.1/", .tls = &s_creds}),
      -EACCES);
  pbl_test_assert_eq(s_fs[0].tx_len, 0U);
}

// Server

static int (*s_handler)(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req);
static struct pbl_net_http_req s_req;
static char s_req_method[16];
static char s_req_path[64];
static char s_req_query[64];
static char s_req_type[64];

static int prv_handler(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req,
                       void *user) {
  pbl_test_assert_ptr_eq(user, &s_handler);
  s_req = *req;
  (void)snprintf(s_req_method, sizeof(s_req_method), "%s", req->method);
  (void)snprintf(s_req_path, sizeof(s_req_path), "%s", req->path);
  (void)snprintf(s_req_query, sizeof(s_req_query), "%s", req->query);
  (void)snprintf(s_req_type, sizeof(s_req_type), "%s", req->content_type);

  return s_handler != nullptr ? s_handler(c, req) : 0;
}

static const struct pbl_net_http_server s_srv = {.handler = prv_handler, .user = &s_handler};

// Serves the request queued on socket 0, as accepted
static int prv_serve(void) {
  s_fs[0].open = true;

  return pbl_net_http_serve_conn(0, &s_srv);
}

static int prv_hello(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  pbl_test_assert_str_eq(pbl_net_http_get_header(c, "x-THING"), "val");
  pbl_test_assert_str_eq(pbl_net_http_get_header(c, "Host"), "h");
  pbl_test_assert(pbl_net_http_get_header(c, "Missing") == nullptr);

  return pbl_net_http_respond(c, 200, "text/plain", "hi", 2U);
}

PBL_TEST(net_http, serve) {
  s_handler = prv_hello;
  fake_sock_rx_str(0, "GET /a/b?x=1&y HTTP/1.1\r\nHost: h\r\nX-Thing:  val \r\n\r\n");

  pbl_test_assert_eq(prv_serve(), 0);

  pbl_test_assert_str_eq(s_req_method, "GET");
  pbl_test_assert_str_eq(s_req_path, "/a/b");
  pbl_test_assert_str_eq(s_req_query, "x=1&y");
  pbl_test_assert_str_eq(s_req_type, "");
  pbl_test_assert_eq(s_req.content_length, 0U);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 200 OK\r\n"
                         "Connection: close\r\n"
                         "Content-Type: text/plain\r\n"
                         "Content-Length: 2\r\n"
                         "\r\n"
                         "hi");
  pbl_test_assert_eq(s_fs[0].closes, 1);
  // Nothing was left to drain
  pbl_test_assert(!s_fs[0].shut);
}

static int s_handler_ret;

static int prv_fail_handler(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  return s_handler_ret;
}

PBL_TEST(net_http, serve_handler_errors) {
  static const struct {
    int ret;
    const char *resp;
  } cases[] = {
    {-ENOENT, "HTTP/1.1 404 Not Found\r\n"},
    {-EOPNOTSUPP, "HTTP/1.1 405 Method Not Allowed\r\n"},
    {-EINVAL, "HTTP/1.1 400 Bad Request\r\n"},
    {-EIO, "HTTP/1.1 500 Internal Server Error\r\n"},
    {0, "HTTP/1.1 500 Internal Server Error\r\n"},
  };

  s_handler = prv_fail_handler;
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    fake_sock_reset();
    fake_sock_rx_str(0, "GET / HTTP/1.1\r\n\r\n");
    s_handler_ret = cases[i].ret;
    pbl_test_assert_eq(prv_serve(), cases[i].ret);
    pbl_test_assert_msg(strncmp(fake_sock_tx_str(0), cases[i].resp, strlen(cases[i].resp)) == 0,
                        "%s", fake_sock_tx_str(0));
  }

  pbl_test_assert(strstr(fake_sock_tx_str(0),
                         "Content-Type: text/plain\r\nContent-Length: 26\r\n\r\n"
                         "500 Internal Server Error\n") != nullptr);
}

PBL_TEST(net_http, serve_bad_requests) {
  static const struct {
    const char *req;
    const char *resp;
  } cases[] = {
    {"GARBAGE\r\n\r\n", "HTTP/1.1 400 "},
    {"GET /\r\n\r\n", "HTTP/1.1 400 "},
    {"G T / HTTP/1.1\r\n\r\n", "HTTP/1.1 400 "},
    {"GET x HTTP/1.1\r\n\r\n", "HTTP/1.1 400 "},
    {"GET /\x01 HTTP/1.1\r\n\r\n", "HTTP/1.1 400 "},
    {"GET / HTTP/2.0\r\n\r\n", "HTTP/1.1 400 "},
    {"GET / HTTP/1.x\r\n\r\n", "HTTP/1.1 400 "},
    {"GET / HTTP/1.10\r\n\r\n", "HTTP/1.1 400 "},
    {"GET / HTTP/1.1\r\nNoColon\r\n\r\n", "HTTP/1.1 400 "},
    {"GET / HTTP/1.1\r\nContent-Length: -1\r\n\r\n", "HTTP/1.1 400 "},
    {"GET / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\n", "HTTP/1.1 400 "},
    {"POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", "HTTP/1.1 411 Length Required\r\n"},
    {"POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\n\r\n", "HTTP/1.1 501 Not Implemented\r\n"},
  };

  s_handler = nullptr;
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(cases); i++) {
    fake_sock_reset();
    fake_sock_rx_str(0, cases[i].req);
    pbl_test_assert_eq(prv_serve(), 0);
    pbl_test_assert_msg(strncmp(fake_sock_tx_str(0), cases[i].resp, strlen(cases[i].resp)) == 0,
                        "case %zu: %s", i, fake_sock_tx_str(0));
    // Drained before closing
    pbl_test_assert(s_fs[0].shut);
    pbl_test_assert(fake_sock_all_closed());
  }
}

PBL_TEST(net_http, serve_nul_in_request) {
  fake_sock_rx(0, "GET /\0 HTTP/1.1\r\n\r\n", 19U);

  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert(strncmp(fake_sock_tx_str(0), "HTTP/1.1 400 ", 13) == 0);
}

PBL_TEST(net_http, serve_too_large) {
  char req[1200];
  size_t n;

  // A line longer than fits
  memset(req, 'a', sizeof(req));
  memcpy(req, "GET /", 5);
  fake_sock_rx(0, req, CONFIG_NET_HTTP_LINE_LEN + 1U);
  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert(
      strncmp(fake_sock_tx_str(0), "HTTP/1.1 431 Request Header Fields Too Large\r\n", 46) == 0);

  // Fields that each fit, more than are kept
  fake_sock_reset();
  n = (size_t)snprintf(req, sizeof(req), "GET / HTTP/1.1\r\n");
  for (int i = 0; i < 12; i++) {
    n += (size_t)snprintf(&req[n], sizeof(req) - n, "X-Field-%02d: %040d\r\n", i, i);
  }
  n += (size_t)snprintf(&req[n], sizeof(req) - n, "\r\n");
  fake_sock_rx(0, req, n);
  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert(strncmp(fake_sock_tx_str(0), "HTTP/1.1 431 ", 13) == 0);
}

PBL_TEST(net_http, serve_no_request) {
  // The connection ends, or the time runs out, before a request: nothing to answer
  pbl_test_assert_eq(prv_serve(), -EPROTO);
  pbl_test_assert_eq(s_fs[0].tx_len, 0U);

  fake_sock_reset();
  s_fs[0].rx_end = -EAGAIN;
  fake_sock_rx_str(0, "GET / HTTP/1.1\r\n");
  pbl_test_assert_eq(prv_serve(), -ETIMEDOUT);
  pbl_test_assert_eq(s_fs[0].tx_len, 0U);
  pbl_test_assert_eq(s_fake_ticks, 1000U + pbl_ms_to_ticks(CONFIG_NET_HTTP_SERVER_TIMEOUT_MS));
}

static char s_read[64];

static int prv_read_all(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  size_t n = 0U;
  int ret;
  char b[4];

  pbl_test_assert_eq(pbl_net_http_read(c, b, 0U), 0);
  while ((ret = pbl_net_http_read(c, b, sizeof(b))) > 0) {
    memcpy(&s_read[n], b, (size_t)ret);
    n += (size_t)ret;
  }
  s_read[n] = '\0';
  if (ret < 0) {
    return ret;
  }

  return pbl_net_http_respond(c, 204, nullptr, nullptr, 0U);
}

PBL_TEST(net_http, serve_reads_body) {
  s_handler = prv_read_all;
  s_read[0] = '\0';
  fake_sock_rx_str(0,
                   "POST /u HTTP/1.1\r\nContent-Length: 11\r\n"
                   "content-type:text/x\r\n\r\nhello");
  fake_sock_rx_str(0, " world");

  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert_str_eq(s_req_type, "text/x");
  pbl_test_assert_eq(s_req.content_length, 11U);
  pbl_test_assert_str_eq(s_read, "hello world");
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n");
  pbl_test_assert(!s_fs[0].shut);

  // A body cut short
  fake_sock_reset();
  fake_sock_rx_str(0, "POST /u HTTP/1.1\r\nContent-Length: 10\r\n\r\nabc");
  pbl_test_assert_eq(prv_serve(), -EPROTO);
  pbl_test_assert_str_eq(s_read, "abc");
  pbl_test_assert(strncmp(fake_sock_tx_str(0), "HTTP/1.1 500 ", 13) == 0);
}

PBL_TEST(net_http, serve_expect_continue) {
  s_handler = prv_read_all;
  fake_sock_rx_str(0, "PUT / HTTP/1.1\r\nExpect: 100-Continue\r\nContent-Length: 3\r\n\r\n");
  fake_sock_rx_str(0, "abc");

  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 100 Continue\r\n\r\n"
                         "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n");

  // Not for HTTP/1.0, and not once the response has started
  fake_sock_reset();
  fake_sock_rx_str(0, "PUT / HTTP/1.0\r\nExpect: 100-continue\r\nContent-Length: 3\r\n\r\nabc");
  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert(strncmp(fake_sock_tx_str(0), "HTTP/1.1 204 ", 13) == 0);

  s_handler = prv_hello;
  fake_sock_reset();
  fake_sock_rx_str(0,
                   "PUT / HTTP/1.1\r\nHost: h\r\nX-Thing: val\r\n"
                   "Expect: 100-continue\r\nContent-Length: 3\r\n\r\n");
  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert(strncmp(fake_sock_tx_str(0), "HTTP/1.1 200 OK\r\n", 17) == 0);
  // The body left unread is drained
  pbl_test_assert(s_fs[0].shut);
}

static int prv_unknown_len(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  int ret = pbl_net_http_respond_start(c, 200, "text/plain", PBL_NET_HTTP_UNKNOWN_LEN);

  ret = ret != 0 ? ret : pbl_net_http_write(c, "ab", 2U);
  ret = ret != 0 ? ret : pbl_net_http_write(c, "", 0U);

  return ret != 0 ? ret : pbl_net_http_write(c, "cde", 3U);
}

PBL_TEST(net_http, serve_unknown_length) {
  s_handler = prv_unknown_len;
  fake_sock_rx_str(0, "GET / HTTP/1.1\r\n\r\n");

  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 200 OK\r\n"
                         "Connection: close\r\n"
                         "Content-Type: text/plain\r\n"
                         "Transfer-Encoding: chunked\r\n"
                         "\r\n"
                         "2\r\nab\r\n"
                         "3\r\ncde\r\n"
                         "0\r\n\r\n");

  // An HTTP/1.0 client gets the body as it is, ended by the connection
  fake_sock_reset();
  fake_sock_rx_str(0, "GET / HTTP/1.0\r\n\r\n");
  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 200 OK\r\n"
                         "Connection: close\r\n"
                         "Content-Type: text/plain\r\n"
                         "\r\n"
                         "abcde");

  // HEAD gets the head only
  fake_sock_reset();
  fake_sock_rx_str(0, "HEAD / HTTP/1.1\r\n\r\n");
  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 200 OK\r\n"
                         "Connection: close\r\n"
                         "Content-Type: text/plain\r\n"
                         "Transfer-Encoding: chunked\r\n"
                         "\r\n");
}

PBL_TEST(net_http, serve_head) {
  s_handler = prv_hello;
  fake_sock_rx_str(0, "HEAD / HTTP/1.1\r\nHost: h\r\nX-Thing: val\r\n\r\n");

  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 200 OK\r\n"
                         "Connection: close\r\n"
                         "Content-Type: text/plain\r\n"
                         "Content-Length: 2\r\n"
                         "\r\n");
}

static int prv_misuse(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  static const struct pbl_net_http_header headers[] = {{"X-Extra", "1"}, {"Cache-Control", "no"}};

  pbl_test_assert_eq(pbl_net_http_write(c, "x", 1U), -EINVAL);
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 99, nullptr, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 1000, nullptr, 0U), -EINVAL);
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 204, nullptr, 1U), -EINVAL);
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 101, nullptr, 1U), -EINVAL);
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 200, "a\nb", 0U), -EINVAL);

  pbl_net_http_set_headers(c, headers, PBL_ARRAY_SIZE(headers));
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 299, nullptr, 3U), 0);
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 200, nullptr, 3U), -EALREADY);
  pbl_test_assert_eq(pbl_net_http_write(c, "abcd", 4U), -EINVAL);
  pbl_test_assert_eq(pbl_net_http_write(c, "ab", 2U), 0);
  pbl_test_assert_eq(pbl_net_http_write(c, "cd", 2U), -EINVAL);

  return pbl_net_http_write(c, "c", 1U);
}

PBL_TEST(net_http, serve_response_misuse) {
  s_handler = prv_misuse;
  fake_sock_rx_str(0, "GET / HTTP/1.1\r\n\r\n");

  pbl_test_assert_eq(prv_serve(), 0);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 299 \r\n"
                         "Connection: close\r\n"
                         "X-Extra: 1\r\n"
                         "Cache-Control: no\r\n"
                         "Content-Length: 3\r\n"
                         "\r\n"
                         "abc");
}

static int prv_bad_headers(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  static const struct pbl_net_http_header headers[] = {{"Bad Name", "1"}};

  pbl_net_http_set_headers(c, headers, 1U);

  return pbl_net_http_respond(c, 200, nullptr, "x", 1U);
}

PBL_TEST(net_http, serve_bad_response_headers) {
  // The fallback response goes without the headers that kept the handler's from starting
  s_handler = prv_bad_headers;
  fake_sock_rx_str(0, "GET / HTTP/1.1\r\n\r\n");

  pbl_test_assert_eq(prv_serve(), -EINVAL);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 400 Bad Request\r\n"
                         "Connection: close\r\n"
                         "Content-Type: text/plain\r\n"
                         "Content-Length: 16\r\n"
                         "\r\n"
                         "400 Bad Request\n");
}

static int prv_start_then_fail(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  pbl_test_assert_eq(pbl_net_http_respond_start(c, 200, nullptr, PBL_NET_HTTP_UNKNOWN_LEN), 0);

  return -EIO;
}

PBL_TEST(net_http, serve_handler_fails_after_starting) {
  s_handler = prv_start_then_fail;
  fake_sock_rx_str(0, "GET / HTTP/1.1\r\n\r\n");

  // No last chunk: the client sees the body cut short
  pbl_test_assert_eq(prv_serve(), -EIO);
  pbl_test_assert_str_eq(fake_sock_tx_str(0),
                         "HTTP/1.1 200 OK\r\n"
                         "Connection: close\r\n"
                         "Transfer-Encoding: chunked\r\n"
                         "\r\n");
}

PBL_TEST(net_http, serve_send_fails) {
  s_handler = prv_hello;
  fake_sock_rx_str(0, "GET / HTTP/1.1\r\nHost: h\r\nX-Thing: val\r\n\r\n");
  s_fs[0].tx_err = -EPIPE;
  s_fs[0].tx_fail_at = 10U;

  pbl_test_assert_eq(prv_serve(), -EPIPE);

  // Nor for a request refused
  fake_sock_reset();
  fake_sock_rx_str(0, "BAD\r\n\r\n");
  s_fs[0].tx_err = -EPIPE;
  pbl_test_assert_eq(prv_serve(), -EPIPE);
  pbl_test_assert(!s_fs[0].shut);
}

PBL_TEST(net_http, serve_accepts) {
  s_handler = prv_fail_handler;
  s_handler_ret = -ENOENT;

  s_fake_accept_ret = -EAGAIN;
  pbl_test_assert_eq(pbl_net_http_serve(3, &s_srv, PBL_SEC(1)), -EAGAIN);

  s_fake_accept_ret = 1;
  fake_sock_rx_str(1, "GET / HTTP/1.1\r\n\r\n");
  pbl_test_assert_eq(pbl_net_http_serve(3, &s_srv, PBL_SEC(1)), -ENOENT);
  pbl_test_assert(strncmp(fake_sock_tx_str(1), "HTTP/1.1 404 ", 13) == 0);
  pbl_test_assert_eq(s_fs[1].closes, 1);
}

PBL_TEST(net_http, serve_https) {
  const struct pbl_net_http_server srv = {
    .handler = prv_handler,
    .user = &s_handler,
    .tls = &s_creds
  };

  s_handler = prv_fail_handler;
  s_handler_ret = -ENOENT;
  fake_sock_rx_str(0, "BAD\r\n\r\n");
  s_fs[0].open = true;

  pbl_test_assert_eq(pbl_net_http_serve_conn(0, &srv), 0);
  pbl_test_assert_ptr_eq(s_fake_tls_creds, &s_creds);
  pbl_test_assert(strncmp(fake_sock_tx_str(0), "HTTP/1.1 400 ", 13) == 0);
  // The session is not shut down under TLS, only drained
  pbl_test_assert(!s_fs[0].shut);

  fake_sock_reset();
  s_fake_tls_ret = -ECONNABORTED;
  s_fs[0].open = true;
  pbl_test_assert_eq(pbl_net_http_serve_conn(0, &srv), -ECONNABORTED);
  pbl_test_assert_eq(s_fs[0].tx_len, 0U);
  pbl_test_assert_eq(s_fs[0].closes, 1);
}

PBL_TEST(net_http, unescape) {
  char s[32];

  strcpy(s, "/a%20b%2Fc%4a%4A+");
  pbl_test_assert_eq(pbl_net_http_unescape(s), 0);
  pbl_test_assert_str_eq(s, "/a b/cJJ+");

  strcpy(s, "plain");
  pbl_test_assert_eq(pbl_net_http_unescape(s), 0);
  pbl_test_assert_str_eq(s, "plain");

  static const char *const bad[] = {"%", "%2", "%zz", "%2g", "%00", "a%0"};

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(bad); i++) {
    strcpy(s, bad[i]);
    pbl_test_assert_msg(pbl_net_http_unescape(s) == -EINVAL, "%s", bad[i]);
  }
}

static int prv_unknown_len_slow(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req) {
  int ret = prv_unknown_len(c, req);

  s_fake_ticks += PBL_MSEC(CONFIG_NET_HTTP_SERVER_TIMEOUT_MS).ticks;

  return ret;
}

PBL_TEST(net_http, last_chunk_after_a_slow_handler) {
  const char *tx;

  s_handler = prv_unknown_len_slow;
  fake_sock_rx_str(0, "GET / HTTP/1.1\r\n\r\n");
  pbl_test_assert_eq(prv_serve(), 0);
  tx = fake_sock_tx_str(0);
  pbl_test_assert_str_eq(&tx[strlen(tx) - 5U], "0\r\n\r\n");
}
