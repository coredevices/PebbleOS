/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/types.h>
#include <pbl/net/tls.h>

/**
 * @defgroup net_http HTTP
 * @ingroup net
 * @brief HTTP/1.1 client and server (RFC 9110, RFC 9112), over TLS for HTTPS.
 *
 * Each request takes a connection of its own, closed after the response. The client gives the
 * response to callbacks as it comes: its headers, then its body, decoded from chunks if it was
 * sent in them. The server serves one connection per call of pbl_net_http_serve() or
 * pbl_net_http_serve_conn(), on the caller's thread, which also runs the handler.
 *
 * @code{.c}
 * static int on_body(const void *data, size_t len, void *user) {
 *   fwrite(data, 1, len, stdout);
 *   return 0;
 * }
 *
 * struct pbl_net_http_response resp = {.on_body = on_body};
 * ret = pbl_net_http_request(&(struct pbl_net_http_request){.url = "http://example.com/"}, &resp,
 *                            PBL_SEC(10));
 * @endcode
 *
 * @code{.c}
 * static int handler(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req,
 *                    void *user) {
 *   static const char page[] = "hello\n";
 *
 *   if (strcmp(req->path, "/") != 0) {
 *     return -ENOENT;
 *   }
 *   return pbl_net_http_respond(c, 200, "text/plain", page, sizeof(page) - 1U);
 * }
 *
 * const struct pbl_net_http_server srv = {.handler = handler};
 * for (;;) {
 *   pbl_net_http_serve(listener, &srv, PBL_FOREVER);
 * }
 * @endcode
 * @{
 */

/** @brief A header field. */
struct pbl_net_http_header {
  /** Name. */
  const char *name;
  /** Value. */
  const char *value;
};

/** @brief A request of the client. */
struct pbl_net_http_request {
  /** Method, @c GET if none. */
  const char *method;
  /** URL: @c http:// or @c https://, a name or an address (IPv6 in brackets), an optional port,
   * and a path with an optional query. */
  const char *url;
  /** Extra header fields, besides Host, Connection, Content-Type and Content-Length. A User-Agent
   * here takes the place of @c CONFIG_NET_HTTP_USER_AGENT. */
  const struct pbl_net_http_header *headers;
  /** Number of @ref headers. */
  size_t n_headers;
  /** Type of the body, if there is one. */
  const char *content_type;
  /** Body, sent with its length. */
  const void *body;
  /** Length of the body. */
  size_t body_len;
  /**
   * Gives the body in pieces, instead of @ref body. It writes up to @p len bytes of it to @p buf
   * and returns how many, or 0 at its end. A negative return ends the request with it. The body is
   * sent with its length if @ref body_len says it, and in chunks, which not every server takes, if
   * it is 0.
   */
  int (*on_send)(void *buf, size_t len, void *user);
  /** Passed to @ref on_send. */
  void *user;
  /** CAs to check an HTTPS server against, and a certificate if it asks for one. */
  const struct pbl_net_tls_creds *tls;
};

/** @brief What the client does with a response. */
struct pbl_net_http_response {
  /**
   * Called for each header field, with its name and value, the value without surrounding
   * whitespace. A negative return ends the request with it.
   */
  int (*on_header)(const char *name, const char *value, void *user);
  /** Called for each piece of the body. A negative return ends the request with it. */
  int (*on_body)(const void *data, size_t len, void *user);
  /** Passed to the callbacks. */
  void *user;
  /** Status code, set once the status line has come. */
  int status;
};

/**
 * @brief Make an HTTP request.
 *
 * Interim (1xx) responses are skipped, and redirections are not followed: their Location field
 * goes to @ref pbl_net_http_response.on_header like any other. A name is tried at its IPv4
 * addresses first, then at its IPv6 ones, until one takes the connection. A response that comes
 * before the whole body was sent, as a refusal does, is taken where the connection still gives it.
 *
 * @param req Request.
 * @param resp Callbacks, and the status code once there is one.
 * @param timeout How long the request may take until the header fields of the response have come,
 * and then how long each wait for more of its body may take. Each wait to send more of the
 * request's body has as long too.
 * @return 0 once the whole response has come, @c -EINVAL for a request that cannot be made, such as
 * an unknown scheme, HTTPS without CAs or a body that does not match its length, @c -ENOENT for a
 * name that does not resolve,
 * @c -EPROTO for a response that is not HTTP/1.x or does not parse, @c -EMSGSIZE for a status or
 * header line longer than @c CONFIG_NET_HTTP_LINE_LEN, @c -ETIMEDOUT, a callback's error, or an
 * error of the connection or the TLS session.
 */
int pbl_net_http_request(const struct pbl_net_http_request *req, struct pbl_net_http_response *resp,
                         pbl_timeout_t timeout);

/** @brief A request to the server. */
struct pbl_net_http_req {
  /** Method, as sent. */
  const char *method;
  /** Path, without the query, as sent: escapes are not decoded, see pbl_net_http_unescape(), and
   * dot segments are not removed. */
  const char *path;
  /** Query, after the @c ?, as sent, or an empty string. */
  const char *query;
  /** Type of the body, or an empty string. */
  const char *content_type;
  /** Length of the body, 0 without one. */
  size_t content_length;
};

/** @brief A connection of the server, being served. */
struct pbl_net_http_conn;

/**
 * @brief Length of a response body that is not known when it starts.
 *
 * The body is sent in chunks and ends when the handler returns 0, or with the connection for an
 * HTTP/1.0 client.
 */
#define PBL_NET_HTTP_UNKNOWN_LEN SIZE_MAX

/** @brief An HTTP server. */
struct pbl_net_http_server {
  /**
   * Answers a request: reads its body with pbl_net_http_read() if it needs it, then responds with
   * pbl_net_http_respond(), or with pbl_net_http_respond_start() and pbl_net_http_write(). Left
   * without a response, the request is answered 404 Not Found for @c -ENOENT, 405 Method Not
   * Allowed for @c -EOPNOTSUPP, 400 Bad Request for @c -EINVAL, and 500 Internal Server Error for
   * other errors or none.
   */
  int (*handler)(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req, void *user);
  /** Passed to the handler. */
  void *user;
  /** Certificate and key for HTTPS, or none for HTTP. */
  const struct pbl_net_tls_creds *tls;
};

/**
 * @brief Serve a connection.
 *
 * Starts TLS on an accepted stream socket for HTTPS, reads a request, has the handler answer it
 * and closes the socket. A request that does not parse is answered 400 Bad Request, one with a line
 * longer than @c CONFIG_NET_HTTP_LINE_LEN or more header fields than fit in
 * @c CONFIG_NET_HTTP_SERVER_HEADERS_LEN 431 Request Header Fields Too Large, and one with a chunked
 * body 411 Length Required. The connection has @c CONFIG_NET_HTTP_SERVER_TIMEOUT_MS for its request
 * to come, and as long for each wait of the handler to read more of the body or to send more of the
 * response.
 *
 * @param s Socket of the connection, closed on return.
 * @param srv Server.
 * @return 0 for a request answered, or an error of the connection or the handler.
 */
int pbl_net_http_serve_conn(int s, const struct pbl_net_http_server *srv);

/**
 * @brief Accept a connection and serve it.
 *
 * As pbl_net_accept() and pbl_net_http_serve_conn(), which a server calls itself to accept on one
 * thread and serve on others, or to tell a wait without a connection from a handler's @c -EAGAIN.
 *
 * @param listener Listening socket.
 * @param srv Server.
 * @param timeout How long to wait for a connection.
 * @return 0 for a request answered, @c -EAGAIN without a connection in time, or an error of the
 * listening socket, the connection or the handler.
 */
int pbl_net_http_serve(int listener, const struct pbl_net_http_server *srv, pbl_timeout_t timeout);

/**
 * @brief Get a header field of the request.
 *
 * @param c Connection.
 * @param name Name, in any case.
 * @return Value, without surrounding whitespace, of the first field of that name, or NULL.
 */
const char *pbl_net_http_get_header(const struct pbl_net_http_conn *c, const char *name);

/**
 * @brief Set the extra header fields of the response.
 *
 * @param c Connection.
 * @param headers Fields, besides Connection, Content-Type and Content-Length, which stay in use
 * until the response has started.
 * @param n_headers Number of @p headers.
 */
void pbl_net_http_set_headers(struct pbl_net_http_conn *c,
                              const struct pbl_net_http_header *headers, size_t n_headers);

/**
 * @brief Read the body of a request.
 *
 * @param c Connection.
 * @param[out] buf Buffer.
 * @param len Room in @p buf.
 * A client that waits for 100 Continue before sending the body gets it from the first call, unless
 * the response has started.
 *
 * @return Bytes read, 0 at the end of the body, or an error of the connection.
 */
int pbl_net_http_read(struct pbl_net_http_conn *c, void *buf, size_t len);

/**
 * @brief Start a response: send its status line and header fields.
 *
 * @param c Connection.
 * @param status Status code, 100 to 999.
 * @param content_type Type of the body, or none.
 * @param len Length of the body, which pbl_net_http_write() then sends: 0 for a 1xx or 204 status,
 * which has no body, or @ref PBL_NET_HTTP_UNKNOWN_LEN.
 * @return 0, @c -EALREADY for a response started already, @c -EINVAL for a bad status code, a body
 * with a status that has none or header fields that are not ones, or an error of the connection.
 */
int pbl_net_http_respond_start(struct pbl_net_http_conn *c, int status, const char *content_type,
                               size_t len);

/**
 * @brief Send body of a response.
 *
 * @param c Connection.
 * @param data Data.
 * @param len Length of @p data, no more than what is left of the length given.
 * @return 0, @c -EINVAL for a response not started or more than its length, or an error of the
 * connection.
 */
int pbl_net_http_write(struct pbl_net_http_conn *c, const void *data, size_t len);

/**
 * @brief Decode the percent escapes of a path or a query, in place.
 *
 * @param s Text, as in @ref pbl_net_http_req.path.
 * @return 0, or @c -EINVAL for an escape that is not two hex digits or stands for a NUL, which
 * leaves @p s partly decoded.
 */
int pbl_net_http_unescape(char *s);

/**
 * @brief Respond with a whole body.
 *
 * @param c Connection.
 * @param status Status code.
 * @param content_type Type of the body, or none.
 * @param body Body.
 * @param len Length of @p body.
 * @return As pbl_net_http_respond_start() and pbl_net_http_write().
 */
int pbl_net_http_respond(struct pbl_net_http_conn *c, int status, const char *content_type,
                         const void *body, size_t len);

/** @} */
