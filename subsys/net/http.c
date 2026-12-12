/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "stream.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pbl/net/dns.h>
#include <pbl/net/http.h>
#include <pbl/net/net.h>
#include <pbl/net/socket.h>
#include <pbl/net/tls.h>
#include <pbl/util/size.h>

#define HTTP_PORT  80U
#define HTTPS_PORT 443U
#define HOST_LEN   254U
#define OUT_LEN    128U
// Addresses of a family tried for a name
#define ADDRS 2U
// How long input left unread is drained before closing, so that the peer gets the response
// rather than a reset
#define LINGER_MS 1000U

// A connection, with what has been received but not taken yet
struct prv_io {
  struct pbl_net__stream st;
  size_t start;
  size_t end;
  char buf[CONFIG_NET_HTTP_LINE_LEN];
  // What is being sent, until it is full or done
  size_t out_len;
  char out[OUT_LEN];
};

struct pbl_net_http_conn {
  struct prv_io io;
  bool head;
  bool http10;
  bool expect_continue;
  bool started;
  bool chunked;
  size_t body_left;
  size_t resp_left;
  const struct pbl_net_http_header *headers;
  size_t n_headers;
  char line[CONFIG_NET_HTTP_LINE_LEN];
  // Names and values of the header fields, each NUL-terminated
  size_t fields_len;
  char fields[CONFIG_NET_HTTP_SERVER_HEADERS_LEN];
};

// Body framing of a response
enum prv_framing {
  FRAMING_NONE,
  FRAMING_LENGTH,
  FRAMING_CHUNKED,
  FRAMING_CLOSE,
};

static int prv_flush(struct prv_io *io) {
  int ret = pbl_net__stream_send(&io->st, io->out, io->out_len);

  io->out_len = 0U;

  return ret;
}

// Queues @p s to be sent, sending what is queued once it is full
static int prv_put_n(struct prv_io *io, const char *s, size_t len) {
  while (len > 0U) {
    size_t n = PBL_MIN(len, sizeof(io->out) - io->out_len);
    int ret;

    memcpy(&io->out[io->out_len], s, n);
    io->out_len += n;
    s += n;
    len -= n;

    if (io->out_len == sizeof(io->out)) {
      ret = prv_flush(io);
      if (ret != 0) {
        return ret;
      }
    }
  }

  return 0;
}

static int prv_put(struct prv_io *io, const char *s) {
  return prv_put_n(io, s, strlen(s));
}

static int prv_put_size(struct prv_io *io, size_t v) {
  char num[24];

  (void)snprintf(num, sizeof(num), "%zu", v);

  return prv_put(io, num);
}

// A chunk of a body sent in chunks (RFC 9112 7.1)
static int prv_send_chunk(struct prv_io *io, const void *data, size_t len) {
  char size[24];
  int ret;

  (void)snprintf(size, sizeof(size), "%zx\r\n", len);
  ret = prv_put(io, size);
  ret = ret != 0 ? ret : prv_flush(io);
  ret = ret != 0 ? ret : pbl_net__stream_send(&io->st, data, len);

  return ret != 0 ? ret : prv_put(io, "\r\n");
}

static int prv_send_last_chunk(struct prv_io *io) {
  int ret = prv_put(io, "0\r\n\r\n");

  return ret != 0 ? ret : prv_flush(io);
}

// What has been received and not taken, waiting for more if there is none: 0 at the end
static int prv_fill(struct prv_io *io) {
  int ret;

  if (io->start < io->end) {
    return (int)(io->end - io->start);
  }

  ret = pbl_net__stream_recv(&io->st, io->buf, sizeof(io->buf));
  io->start = 0U;
  io->end = ret > 0 ? (size_t)ret : 0U;

  return ret;
}

// The next line, without its CRLF or LF, NUL-terminated in place: -EBADMSG for one with a NUL
static int prv_line(struct prv_io *io, char **line) {
  size_t scanned = 0U;

  for (;;) {
    char *nl = memchr(&io->buf[io->start + scanned], '\n', io->end - io->start - scanned);
    int ret;

    if (nl != nullptr) {
      if (memchr(&io->buf[io->start], '\0', (size_t)(nl - &io->buf[io->start])) != nullptr) {
        return -EBADMSG;
      }
      *nl = '\0';
      if (nl > &io->buf[io->start] && nl[-1] == '\r') {
        nl[-1] = '\0';
      }
      *line = &io->buf[io->start];
      io->start = (size_t)(nl - io->buf) + 1U;
      return 0;
    }

    scanned = io->end - io->start;
    if (io->start > 0U) {
      memmove(io->buf, &io->buf[io->start], scanned);
      io->start = 0U;
      io->end = scanned;
    }
    if (io->end == sizeof(io->buf)) {
      return -EMSGSIZE;
    }

    ret = pbl_net__stream_recv(&io->st, &io->buf[io->end], sizeof(io->buf) - io->end);
    if (ret < 0) {
      return ret;
    }
    if (ret == 0) {
      return -EPROTO;
    }
    io->end += (size_t)ret;
  }
}

static char prv_lower(char c) {
  return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static bool prv_ieq(const char *a, const char *b) {
  while (*a != '\0' && prv_lower(*a) == prv_lower(*b)) {
    a++;
    b++;
  }

  return *a == '\0' && *b == '\0';
}

// A token character (RFC 9110 5.6.2)
static bool prv_tchar(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c != '\0' && strchr("!#$%&'*+-.^_`|~", c) != nullptr);
}

static bool prv_token(const char *s) {
  if (*s == '\0') {
    return false;
  }
  for (; *s != '\0'; s++) {
    if (!prv_tchar(*s)) {
      return false;
    }
  }

  return true;
}

// Without control characters, which would end a line
static bool prv_text(const char *s) {
  for (; *s != '\0'; s++) {
    if ((unsigned char)*s < 0x20U && *s != '\t') {
      return false;
    }
    if (*s == 0x7f) {
      return false;
    }
  }

  return true;
}

static bool prv_headers_ok(const struct pbl_net_http_header *headers, size_t n) {
  for (size_t i = 0U; i < n; i++) {
    if (!prv_token(headers[i].name) || !prv_text(headers[i].value)) {
      return false;
    }
  }

  return true;
}

static int prv_put_headers(struct prv_io *io, const struct pbl_net_http_header *headers, size_t n) {
  int ret = 0;

  for (size_t i = 0U; ret == 0 && i < n; i++) {
    ret = prv_put(io, headers[i].name);
    ret = ret != 0 ? ret : prv_put(io, ": ");
    ret = ret != 0 ? ret : prv_put(io, headers[i].value);
    ret = ret != 0 ? ret : prv_put(io, "\r\n");
  }

  return ret;
}

static int prv_hex(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  c = prv_lower(c);

  return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}

int pbl_net_http_unescape(char *s) {
  char *out = s;

  for (; *s != '\0'; s++) {
    if (*s == '%') {
      int hi = prv_hex(s[1]);
      int lo = hi >= 0 ? prv_hex(s[2]) : -1;

      if (lo < 0 || (hi == 0 && lo == 0)) {
        return -EINVAL;
      }
      *out++ = (char)((hi << 4) | lo);
      s += 2;
    } else {
      *out++ = *s;
    }
  }
  *out = '\0';

  return 0;
}

// A header line split into its name and its value without surrounding whitespace
static int prv_field(char *line, char **name, char **value) {
  char *colon = strchr(line, ':');
  char *end;

  if (colon == nullptr) {
    return -EPROTO;
  }
  *colon = '\0';
  if (!prv_token(line)) {
    return -EPROTO;
  }

  *name = line;
  *value = colon + 1;
  while (**value == ' ' || **value == '\t') {
    (*value)++;
  }
  end = *value + strlen(*value);
  while (end > *value && (end[-1] == ' ' || end[-1] == '\t')) {
    *--end = '\0';
  }

  return prv_text(*value) ? 0 : -EPROTO;
}

// Decimal digits only, as Content-Length is
static int prv_parse_length(const char *s, size_t *v) {
  size_t n = 0U;

  if (*s == '\0') {
    return -EPROTO;
  }
  for (; *s != '\0'; s++) {
    if (*s < '0' || *s > '9' || n > (SIZE_MAX - 9U) / 10U) {
      return -EPROTO;
    }
    n = n * 10U + (size_t)(*s - '0');
  }
  *v = n;

  return 0;
}

// Content-Length, the same value if repeated
static int prv_content_length(const char *value, bool *seen, size_t *len) {
  size_t v;

  if (prv_parse_length(value, &v) != 0 || (*seen && v != *len)) {
    return -EPROTO;
  }
  *seen = true;
  *len = v;

  return 0;
}

static bool prv_ows(char c) {
  return c == ' ' || c == '\t';
}

// Whether the last coding of the list is chunked, empty elements skipped (RFC 9110 5.6.1):
// @p prev for a list without codings, which adds none to the lines before
static bool prv_chunked(const char *value, bool prev) {
  static const char chunked[] = "chunked";
  size_t end = strlen(value);
  size_t start;

  while (end > 0U && (prv_ows(value[end - 1U]) || value[end - 1U] == ',')) {
    end--;
  }
  if (end == 0U) {
    return prev;
  }
  start = end;
  while (start > 0U && value[start - 1U] != ',') {
    start--;
  }
  while (start < end && prv_ows(value[start])) {
    start++;
  }

  if (end - start != sizeof(chunked) - 1U) {
    return false;
  }
  for (size_t i = 0U; i < sizeof(chunked) - 1U; i++) {
    if (prv_lower(value[start + i]) != chunked[i]) {
      return false;
    }
  }

  return true;
}

// Client

struct prv_url {
  bool tls;
  bool ipv6;
  uint16_t port;
  char host[HOST_LEN + 1U];
  const char *path;
  size_t path_len;
};

static int prv_parse_url(const char *url, struct prv_url *u) {
  const char *p;
  const char *host;
  size_t host_len;

  for (const char *c = url; *c != '\0'; c++) {
    if ((unsigned char)*c <= ' ' || *c == 0x7f) {
      return -EINVAL;
    }
  }

  if (strncmp(url, "http://", 7) == 0) {
    u->tls = false;
    u->port = HTTP_PORT;
    p = &url[7];
  } else if (strncmp(url, "https://", 8) == 0) {
    u->tls = true;
    u->port = HTTPS_PORT;
    p = &url[8];
  } else {
    return -EINVAL;
  }

  u->ipv6 = *p == '[';
  if (u->ipv6) {
    host = p + 1;
    p = strchr(host, ']');
    if (p == nullptr) {
      return -EINVAL;
    }
    host_len = (size_t)(p - host);
    p++;
  } else {
    host = p;
    host_len = strcspn(p, ":/?#");
    p += host_len;
  }

  // No user information
  if (host_len == 0U || host_len > HOST_LEN || memchr(host, '@', host_len) != nullptr) {
    return -EINVAL;
  }
  memcpy(u->host, host, host_len);
  u->host[host_len] = '\0';

  if (*p == ':') {
    unsigned long port = 0UL;
    size_t digits = 0U;

    for (p++; *p >= '0' && *p <= '9' && digits < 5U; p++, digits++) {
      port = port * 10UL + (unsigned long)(*p - '0');
    }
    if (digits == 0U || port == 0UL || port > UINT16_MAX) {
      return -EINVAL;
    }
    u->port = (uint16_t)port;
  }

  if (*p != '\0' && *p != '/' && *p != '?' && *p != '#') {
    return -EINVAL;
  }

  // Without the fragment, which stays with the client
  u->path = p;
  u->path_len = strcspn(p, "#");

  return 0;
}

// Connects to @p addr, in half of the time left if another address may be tried after it
static int prv_connect_to(struct prv_io *io, const struct pbl_net_sockaddr *addr, bool last) {
  pbl_timeout_t left;
  int ret = pbl_net__stream_left(&io->st, &left);
  int s;

  if (ret != 0) {
    return ret;
  }
  if (!last && !pbl_timeout_is_forever(left)) {
    left = PBL_TICKS(left.ticks / 2U);
  }

  s = pbl_net_socket((enum pbl_net_family)addr->family, PBL_NET_STREAM);
  if (s < 0) {
    return s;
  }

  ret = pbl_net_connect(s, addr, left);
  if (ret != 0) {
    (void)pbl_net_close(s);
    return ret == -EAGAIN ? -ETIMEDOUT : ret;
  }
  io->st.s = s;

  return 0;
}

// Connects to the host: for a name, to the first of its addresses that takes the connection, the
// IPv4 ones before the IPv6 ones
static int prv_connect(struct prv_io *io, const struct prv_url *u) {
  static const enum pbl_net_family families[] = {PBL_NET_IPV4, PBL_NET_IPV6};
  struct pbl_net_sockaddr addrs[ADDRS * PBL_ARRAY_SIZE(families)];
  size_t n = 0U;
  int err = -ENOENT;

  memset(addrs, 0, sizeof(addrs));
  addrs[0].port = u->port;

  if (u->ipv6) {
    addrs[0].family = PBL_NET_IPV6;
    if (pbl_net_ipv6_from_str(u->host, &addrs[0].ipv6) != 0) {
      return -EINVAL;
    }
    return prv_connect_to(io, &addrs[0], true);
  }

  if (pbl_net_ipv4_from_str(u->host, &addrs[0].ipv4) == 0) {
    addrs[0].family = PBL_NET_IPV4;
    return prv_connect_to(io, &addrs[0], true);
  }

  for (size_t f = 0U; f < PBL_ARRAY_SIZE(families); f++) {
    pbl_timeout_t left;
    int ret = pbl_net__stream_left(&io->st, &left);

    if (ret == 0) {
      // The addresses there are do not lose all their time to a lookup for more
      if (n > 0U && !pbl_timeout_is_forever(left)) {
        left = PBL_TICKS(left.ticks / 2U);
      }
      ret = pbl_net_resolve(u->host, families[f], &addrs[n], ADDRS, left);
    }
    if (ret == -EINVAL) {
      return ret;
    }
    if (ret < 0) {
      err = n == 0U && f == 0U ? ret : err;
      continue;
    }
    n += (size_t)ret;
  }

  for (size_t i = 0U; i < n; i++) {
    int ret;

    addrs[i].port = u->port;
    ret = prv_connect_to(io, &addrs[i], i + 1U == n);
    if (ret == 0) {
      return 0;
    }
    if (i == 0U) {
      err = ret;
    }
  }

  return err;
}

static bool prv_has_header(const struct pbl_net_http_request *req, const char *name) {
  for (size_t i = 0U; i < req->n_headers; i++) {
    if (prv_ieq(req->headers[i].name, name)) {
      return true;
    }
  }

  return false;
}

static int prv_send_head(struct prv_io *io, const struct pbl_net_http_request *req,
                         const struct prv_url *u, const char *method) {
  int ret;

  ret = prv_put(io, method);
  ret = ret != 0 ? ret : prv_put(io, " ");
  if (ret == 0 && (u->path_len == 0U || u->path[0] != '/')) {
    ret = prv_put(io, "/");
  }
  ret = ret != 0 ? ret : prv_put_n(io, u->path, u->path_len);
  ret = ret != 0 ? ret : prv_put(io, " HTTP/1.1\r\nHost: ");
  ret = ret != 0 ? ret : prv_put(io, u->ipv6 ? "[" : "");
  ret = ret != 0 ? ret : prv_put(io, u->host);
  ret = ret != 0 ? ret : prv_put(io, u->ipv6 ? "]" : "");
  if (ret == 0 && u->port != (u->tls ? HTTPS_PORT : HTTP_PORT)) {
    ret = prv_put(io, ":");
    ret = ret != 0 ? ret : prv_put_size(io, u->port);
  }
  ret = ret != 0 ? ret : prv_put(io, "\r\nConnection: close\r\n");

  if (ret == 0 && req->content_type != nullptr) {
    ret = prv_put(io, "Content-Type: ");
    ret = ret != 0 ? ret : prv_put(io, req->content_type);
    ret = ret != 0 ? ret : prv_put(io, "\r\n");
  }
  if (ret == 0 && sizeof(CONFIG_NET_HTTP_USER_AGENT) > 1U && !prv_has_header(req, "User-Agent")) {
    ret = prv_put(io, "User-Agent: " CONFIG_NET_HTTP_USER_AGENT "\r\n");
  }
  if (ret == 0 && (req->body != nullptr || req->body_len > 0U)) {
    ret = prv_put(io, "Content-Length: ");
    ret = ret != 0 ? ret : prv_put_size(io, req->body_len);
    ret = ret != 0 ? ret : prv_put(io, "\r\n");
  } else if (ret == 0 && req->on_send != nullptr) {
    ret = prv_put(io, "Transfer-Encoding: chunked\r\n");
  } else if (ret == 0 && (strcmp(method, "POST") == 0 || strcmp(method, "PUT") == 0 ||
                          strcmp(method, "PATCH") == 0)) {
    ret = prv_put(io, "Content-Length: 0\r\n");
  }

  ret = ret != 0 ? ret : prv_put_headers(io, req->headers, req->n_headers);
  ret = ret != 0 ? ret : prv_put(io, "\r\n");

  return ret != 0 ? ret : prv_flush(io);
}

// Sends the body: @p local is set for an error that is not of the connection
static int prv_send_body(struct prv_io *io, const struct pbl_net_http_request *req, bool *local) {
  bool chunked = req->body_len == 0U;
  size_t left = req->body_len;
  int ret = 0;

  if (req->on_send == nullptr) {
    return pbl_net__stream_send(&io->st, req->body, req->body_len);
  }

  while (ret == 0 && (chunked || left > 0U)) {
    size_t room = chunked ? sizeof(io->buf) : PBL_MIN(left, sizeof(io->buf));
    int n = req->on_send(io->buf, room, req->user);

    if (n < 0 || (size_t)n > room || (n == 0 && !chunked)) {
      *local = true;
      return n < 0 ? n : -EINVAL;
    }
    if (n == 0) {
      break;
    }

    if (chunked) {
      ret = prv_send_chunk(io, io->buf, (size_t)n);
    } else {
      ret = pbl_net__stream_send(&io->st, io->buf, (size_t)n);
      left -= (size_t)n;
    }
  }

  if (ret == 0 && chunked) {
    ret = prv_send_last_chunk(io);
  }

  return ret;
}

// A line of a response
static int prv_resp_line(struct prv_io *io, char **line) {
  int ret = prv_line(io, line);

  return ret == -EBADMSG ? -EPROTO : ret;
}

// The status line, "HTTP/1.x NNN reason"
static int prv_status(const char *line, int *status) {
  if (strncmp(line, "HTTP/1.", 7) != 0 || line[7] < '0' || line[7] > '9' || line[8] != ' ' ||
      line[9] < '1' || line[9] > '9' || line[10] < '0' || line[10] > '9' || line[11] < '0' ||
      line[11] > '9' || (line[12] != ' ' && line[12] != '\0')) {
    return -EPROTO;
  }
  *status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');

  return 0;
}

static int prv_deliver_body(struct prv_io *io, struct pbl_net_http_response *resp, size_t len,
                            bool to_close) {
  while (to_close || len > 0U) {
    int ret = prv_fill(io);
    size_t n;

    if (ret < 0) {
      return ret;
    }
    if (ret == 0) {
      return to_close ? 0 : -EPROTO;
    }

    n = to_close ? (size_t)ret : PBL_MIN(len, (size_t)ret);
    if (resp->on_body != nullptr) {
      ret = resp->on_body(&io->buf[io->start], n, resp->user);
      if (ret < 0) {
        return ret;
      }
    }
    io->start += n;
    len -= to_close ? 0U : n;
  }

  return 0;
}

// Each wait for more of the body has the time of the request anew
static int prv_deliver(struct prv_io *io, struct pbl_net_http_response *resp, size_t len,
                       bool to_close) {
  int ret;

  io->st.idle = true;
  ret = prv_deliver_body(io, resp, len, to_close);
  io->st.idle = false;

  return ret;
}

static int prv_chunks(struct prv_io *io, struct pbl_net_http_response *resp) {
  for (;;) {
    char *line;
    size_t size = 0U;
    size_t digits = 0U;
    int ret = prv_resp_line(io, &line);

    if (ret != 0) {
      return ret;
    }

    for (; *line != '\0' && *line != ';' && *line != ' ' && *line != '\t'; line++, digits++) {
      int d = prv_hex(*line);

      if (d < 0 || size > (SIZE_MAX >> 4)) {
        return -EPROTO;
      }
      size = (size << 4) | (size_t)d;
    }
    if (digits == 0U) {
      return -EPROTO;
    }

    if (size == 0U) {
      // Trailer fields, which are not passed on, up to the empty line
      do {
        ret = prv_resp_line(io, &line);
      } while (ret == 0 && line[0] != '\0');
      return ret;
    }

    ret = prv_deliver(io, resp, size, false);
    if (ret == 0) {
      ret = prv_resp_line(io, &line);
    }
    if (ret != 0) {
      return ret;
    }
    if (line[0] != '\0') {
      return -EPROTO;
    }
  }
}

static int prv_response(struct prv_io *io, struct pbl_net_http_response *resp, bool head) {
  enum prv_framing framing;
  bool seen_length, coded, chunked;
  size_t length;
  char *line;
  int ret;

  // Interim responses come before the final one
  do {
    ret = prv_resp_line(io, &line);
    if (ret == 0) {
      ret = prv_status(line, &resp->status);
    }
    if (ret != 0) {
      return ret;
    }

    seen_length = false;
    coded = false;
    chunked = false;
    length = 0U;

    for (;;) {
      char *name, *value;

      ret = prv_resp_line(io, &line);
      if (ret != 0) {
        return ret;
      }
      if (line[0] == '\0') {
        break;
      }

      ret = prv_field(line, &name, &value);
      if (ret != 0) {
        return ret;
      }

      if (prv_ieq(name, "Content-Length")) {
        ret = prv_content_length(value, &seen_length, &length);
      } else if (prv_ieq(name, "Transfer-Encoding")) {
        coded = true;
        chunked = prv_chunked(value, chunked);
      }
      if (ret == 0 && resp->status >= 200 && resp->on_header != nullptr) {
        ret = resp->on_header(name, value, resp->user);
      }
      if (ret != 0) {
        return ret;
      }
    }
  } while (resp->status >= 100 && resp->status < 200 && resp->status != 101);

  if (resp->status == 101) {
    return -EPROTO;
  }

  // Transfer-Encoding takes over Content-Length
  if (head || resp->status == 204 || resp->status == 304) {
    framing = FRAMING_NONE;
  } else if (coded) {
    framing = chunked ? FRAMING_CHUNKED : FRAMING_CLOSE;
  } else if (seen_length) {
    framing = FRAMING_LENGTH;
  } else {
    framing = FRAMING_CLOSE;
  }

  switch (framing) {
    case FRAMING_LENGTH:
      return prv_deliver(io, resp, length, false);
    case FRAMING_CHUNKED:
      return prv_chunks(io, resp);
    case FRAMING_CLOSE:
      return prv_deliver(io, resp, 0U, true);
    default:
      return 0;
  }
}

static bool prv_request_ok(const struct pbl_net_http_request *req, const char *method) {
  if (!prv_token(method) || (req->content_type != nullptr && !prv_text(req->content_type))) {
    return false;
  }
  if (req->on_send != nullptr ? req->body != nullptr
                              : (req->body == nullptr && req->body_len > 0U)) {
    return false;
  }

  return prv_headers_ok(req->headers, req->n_headers);
}

int pbl_net_http_request(const struct pbl_net_http_request *req, struct pbl_net_http_response *resp,
                         pbl_timeout_t timeout) {
  const char *method = req->method != nullptr ? req->method : "GET";
  struct prv_url u;
  struct prv_io io;
  int ret;

  resp->status = 0;

  if (req->url == nullptr || !prv_request_ok(req, method) || prv_parse_url(req->url, &u) != 0) {
    return -EINVAL;
  }
#ifdef CONFIG_NET_TLS
  if (u.tls && req->tls == nullptr) {
    return -EINVAL;
  }
#else
  if (u.tls) {
    return -EINVAL;
  }
#endif

  memset(&io, 0, sizeof(io));
  pbl_net__stream_deadline(&io.st, timeout);

  ret = prv_connect(&io, &u);
  if (ret != 0) {
    return ret;
  }

#ifdef CONFIG_NET_TLS
  if (u.tls) {
    pbl_timeout_t left;

    io.st.tls = true;
    ret = pbl_net__stream_left(&io.st, &left);
    if (ret == 0) {
      ret = pbl_net_tls_connect(io.st.s, u.host, req->tls, left);
    }
  }
#endif

  ret = ret != 0 ? ret : prv_send_head(&io, req, &u, method);
  if (ret == 0) {
    bool local = false;

    io.st.idle = true;
    ret = prv_send_body(&io, req, &local);
    io.st.idle = false;

    // The response may have come before the whole body was taken
    if (ret == 0 || (!local && (ret == -ECONNRESET || ret == -EPIPE))) {
      int err = prv_response(&io, resp, strcmp(method, "HEAD") == 0);

      ret = (err == 0 || ret == 0) ? err : ret;
    }
  }

  (void)pbl_net__stream_close(&io.st);

  return ret;
}

// Server

static const char *prv_reason(int status) {
  static const struct {
    int status;
    const char *reason;
  } reasons[] = {
    {100, "Continue"},
    {200, "OK"},
    {201, "Created"},
    {204, "No Content"},
    {301, "Moved Permanently"},
    {302, "Found"},
    {304, "Not Modified"},
    {400, "Bad Request"},
    {403, "Forbidden"},
    {404, "Not Found"},
    {405, "Method Not Allowed"},
    {411, "Length Required"},
    {413, "Content Too Large"},
    {431, "Request Header Fields Too Large"},
    {500, "Internal Server Error"},
    {501, "Not Implemented"},
    {503, "Service Unavailable"},
  };

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(reasons); i++) {
    if (reasons[i].status == status) {
      return reasons[i].reason;
    }
  }

  return "";
}

const char *pbl_net_http_get_header(const struct pbl_net_http_conn *c, const char *name) {
  for (size_t i = 0U; i < c->fields_len;) {
    const char *field = &c->fields[i];
    const char *value = field + strlen(field) + 1U;

    if (prv_ieq(field, name)) {
      return value;
    }
    i = (size_t)(value - c->fields) + strlen(value) + 1U;
  }

  return nullptr;
}

void pbl_net_http_set_headers(struct pbl_net_http_conn *c,
                              const struct pbl_net_http_header *headers, size_t n_headers) {
  c->headers = headers;
  c->n_headers = n_headers;
}

int pbl_net_http_respond_start(struct pbl_net_http_conn *c, int status, const char *content_type,
                               size_t len) {
  // Statuses that have neither a body nor its length (RFC 9110 8.6)
  bool no_body = status < 200 || status == 204;
  char line[48];
  int ret;

  if (c->started) {
    return -EALREADY;
  }
  if (status < 100 || status > 999 || (content_type != nullptr && !prv_text(content_type)) ||
      (no_body && len > 0U) || !prv_headers_ok(c->headers, c->n_headers)) {
    return -EINVAL;
  }
  c->started = true;
  c->expect_continue = false;
  c->chunked = len == PBL_NET_HTTP_UNKNOWN_LEN;
  c->resp_left = c->head ? 0U : len;
  // The handler may have taken long: the time to send starts now
  c->io.st.idle = true;

  (void)snprintf(line, sizeof(line), "HTTP/1.1 %d ", status);
  ret = prv_put(&c->io, line);
  ret = ret != 0 ? ret : prv_put(&c->io, prv_reason(status));
  ret = ret != 0 ? ret : prv_put(&c->io, "\r\nConnection: close\r\n");
  if (ret == 0 && content_type != nullptr) {
    ret = prv_put(&c->io, "Content-Type: ");
    ret = ret != 0 ? ret : prv_put(&c->io, content_type);
    ret = ret != 0 ? ret : prv_put(&c->io, "\r\n");
  }
  ret = ret != 0 ? ret : prv_put_headers(&c->io, c->headers, c->n_headers);
  // An HTTP/1.0 client takes no chunks: its body ends with the connection
  if (ret == 0 && c->chunked && !c->http10) {
    ret = prv_put(&c->io, "Transfer-Encoding: chunked\r\n");
  } else if (ret == 0 && !c->chunked && !no_body) {
    ret = prv_put(&c->io, "Content-Length: ");
    ret = ret != 0 ? ret : prv_put_size(&c->io, len);
    ret = ret != 0 ? ret : prv_put(&c->io, "\r\n");
  }
  ret = ret != 0 ? ret : prv_put(&c->io, "\r\n");
  ret = ret != 0 ? ret : prv_flush(&c->io);
  c->io.st.idle = false;

  return ret;
}

int pbl_net_http_write(struct pbl_net_http_conn *c, const void *data, size_t len) {
  int ret;

  if (!c->started || (!c->head && len > c->resp_left)) {
    return -EINVAL;
  }
  if (c->head || len == 0U) {
    return 0;
  }

  c->io.st.idle = true;
  if (c->chunked && !c->http10) {
    ret = prv_send_chunk(&c->io, data, len);
  } else {
    c->resp_left -= c->chunked ? 0U : len;
    ret = pbl_net__stream_send(&c->io.st, data, len);
  }
  c->io.st.idle = false;

  return ret;
}

int pbl_net_http_respond(struct pbl_net_http_conn *c, int status, const char *content_type,
                         const void *body, size_t len) {
  int ret = pbl_net_http_respond_start(c, status, content_type, len);

  return ret != 0 ? ret : pbl_net_http_write(c, body, len);
}

int pbl_net_http_read(struct pbl_net_http_conn *c, void *buf, size_t len) {
  int ret;

  if (c->body_left == 0U || len == 0U) {
    return 0;
  }

  c->io.st.idle = true;
  ret = 0;
  if (c->expect_continue) {
    c->expect_continue = false;
    ret = prv_put(&c->io, "HTTP/1.1 100 Continue\r\n\r\n");
    ret = ret != 0 ? ret : prv_flush(&c->io);
  }
  ret = ret != 0 ? ret : prv_fill(&c->io);
  c->io.st.idle = false;
  if (ret <= 0) {
    return ret == 0 ? -EPROTO : ret;
  }

  len = PBL_MIN(PBL_MIN(len, (size_t)ret), c->body_left);
  memcpy(buf, &c->io.buf[c->io.start], len);
  c->io.start += len;
  c->body_left -= len;

  return (int)len;
}

// A line of a request, or the status to answer one that cannot be taken with
static int prv_req_line(struct prv_io *io, char **line) {
  int ret = prv_line(io, line);

  if (ret == -EMSGSIZE) {
    return 431;
  }

  return ret == -EBADMSG ? 400 : ret;
}

static int prv_keep_header(struct pbl_net_http_conn *c, const char *name, const char *value) {
  size_t name_len = strlen(name) + 1U;
  size_t value_len = strlen(value) + 1U;

  if (name_len + value_len > sizeof(c->fields) - c->fields_len) {
    return -ENOSPC;
  }
  memcpy(&c->fields[c->fields_len], name, name_len);
  memcpy(&c->fields[c->fields_len + name_len], value, value_len);
  c->fields_len += name_len + value_len;

  return 0;
}

// The request line and fields, or the status to answer with
static int prv_read_request(struct pbl_net_http_conn *c, struct pbl_net_http_req *req) {
  bool seen_length = false;
  char *line, *target, *version, *query;
  const char *type;
  int ret;

  ret = prv_req_line(&c->io, &line);
  if (ret != 0) {
    return ret;
  }
  strcpy(c->line, line);

  // method SP request-target SP HTTP-version, the target in origin form
  target = strchr(c->line, ' ');
  version = target != nullptr ? strchr(target + 1, ' ') : nullptr;
  if (version == nullptr) {
    return 400;
  }
  *target++ = '\0';
  *version++ = '\0';
  if (!prv_token(c->line) || target[0] != '/' || !prv_text(target) ||
      strncmp(version, "HTTP/1.", 7) != 0 || version[7] < '0' || version[7] > '9' ||
      version[8] != '\0') {
    return 400;
  }

  query = strchr(target, '?');
  if (query != nullptr) {
    *query++ = '\0';
  }

  *req = (struct pbl_net_http_req){
    .method = c->line,
    .path = target,
    .query = query != nullptr ? query : "",
  };
  c->head = strcmp(c->line, "HEAD") == 0;
  c->http10 = version[7] == '0';

  for (;;) {
    char *name, *value;

    ret = prv_req_line(&c->io, &line);
    if (ret != 0) {
      return ret;
    }
    if (line[0] == '\0') {
      break;
    }
    if (prv_field(line, &name, &value) != 0) {
      return 400;
    }

    if (prv_ieq(name, "Content-Length")) {
      if (prv_content_length(value, &seen_length, &req->content_length) != 0) {
        return 400;
      }
    } else if (prv_ieq(name, "Transfer-Encoding")) {
      return prv_chunked(value, false) ? 411 : 501;
    } else if (prv_ieq(name, "Expect")) {
      c->expect_continue = !c->http10 && prv_ieq(value, "100-continue");
    }
    if (prv_keep_header(c, name, value) != 0) {
      return 431;
    }
  }

  type = pbl_net_http_get_header(c, "Content-Type");
  req->content_type = type != nullptr ? type : "";
  c->body_left = req->content_length;

  return 0;
}

static int prv_error_status(int ret) {
  switch (ret) {
    case -ENOENT:
      return 404;
    case -EOPNOTSUPP:
      return 405;
    case -EINVAL:
      return 400;
    default:
      return 500;
  }
}

static void prv_linger(struct prv_io *io) {
  if (!io->st.tls) {
    (void)pbl_net_shutdown(io->st.s);
  }

  pbl_net__stream_deadline(&io->st, PBL_MSEC(LINGER_MS));
  while (pbl_net__stream_recv(&io->st, io->buf, sizeof(io->buf)) > 0) {
  }
}

static int prv_respond_error(struct pbl_net_http_conn *c, int status) {
  char body[48];
  int len = snprintf(body, sizeof(body), "%d %s\n", status, prv_reason(status));

  // Those of the handler may be gone, or be what kept its response from starting
  c->headers = nullptr;
  c->n_headers = 0U;

  return pbl_net_http_respond(c, status, "text/plain", body, (size_t)len);
}

int pbl_net_http_serve_conn(int s, const struct pbl_net_http_server *srv) {
  struct pbl_net_http_conn c;
  struct pbl_net_http_req req;
  int ret;

  memset(&c, 0, sizeof(c));
  c.io.st.s = s;
  pbl_net__stream_deadline(&c.io.st, PBL_MSEC(CONFIG_NET_HTTP_SERVER_TIMEOUT_MS));

#ifdef CONFIG_NET_TLS
  if (srv->tls != nullptr) {
    pbl_timeout_t left;

    c.io.st.tls = true;
    ret = pbl_net__stream_left(&c.io.st, &left);
    if (ret == 0) {
      ret = pbl_net_tls_accept(s, srv->tls, left);
    }
    if (ret != 0) {
      (void)pbl_net__stream_close(&c.io.st);
      return ret;
    }
  }
#else
  if (srv->tls != nullptr) {
    (void)pbl_net_close(s);
    return -EINVAL;
  }
#endif

  ret = prv_read_request(&c, &req);
  if (ret > 0) {
    ret = prv_respond_error(&c, ret);
    if (ret == 0) {
      prv_linger(&c.io);
    }
  } else if (ret == 0) {
    ret = srv->handler(&c, &req, srv->user);
    if (!c.started) {
      int err = prv_respond_error(&c, prv_error_status(ret));

      ret = ret < 0 ? ret : err;
    } else if (ret == 0 && c.chunked && !c.http10 && !c.head) {
      ret = prv_send_last_chunk(&c.io);
    }
    if (c.body_left > 0U || c.io.start < c.io.end) {
      prv_linger(&c.io);
    }
  }

  (void)pbl_net__stream_close(&c.io.st);

  return ret;
}

int pbl_net_http_serve(int listener, const struct pbl_net_http_server *srv, pbl_timeout_t timeout) {
  int s = pbl_net_accept(listener, nullptr, timeout);

  return s < 0 ? s : pbl_net_http_serve_conn(s, srv);
}
