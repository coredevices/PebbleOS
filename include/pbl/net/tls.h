/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/types.h>

/**
 * @defgroup net_tls TLS
 * @ingroup net
 * @brief TLS 1.2 and 1.3 (RFC 5246, RFC 8446) over stream sockets.
 *
 * A connected stream socket becomes a TLS session with pbl_net_tls_connect() on the client side
 * or pbl_net_tls_accept() on the server side, then carries data with pbl_net_tls_send() and
 * pbl_net_tls_recv(), and ends with pbl_net_tls_close(), which closes the socket too. Up to
 * @c CONFIG_NET_TLS_SESSIONS sessions run at once, each with its buffers and handshake state on
 * the heap. A session is used from one thread at a time.
 *
 * A client always checks the server's certificate chain against the CAs it is given, and the name
 * in it against the host it connects to, which it also sends (SNI); a server presents its chain
 * and key. Certificates are checked against the wall clock, which has to be set first, for
 * instance from an NTP server (pbl/net/sntp.h). Key exchanges are ECDHE on X25519, P-256 or P-384;
 * ciphers AES-GCM and ChaCha20-Poly1305; signatures ECDSA and RSA.
 *
 * @code{.c}
 * extern const uint8_t ca_pem[];
 * extern const size_t ca_pem_len;
 * const struct pbl_net_tls_creds creds = {.ca = ca_pem, .ca_len = ca_pem_len};
 *
 * int s = pbl_net_socket(PBL_NET_IPV4, PBL_NET_STREAM);
 * pbl_net_connect(s, &server, PBL_SEC(5));
 * if (pbl_net_tls_connect(s, "example.com", &creds, PBL_SEC(10)) == 0) {
 *   pbl_net_tls_send(s, req, req_len, PBL_SEC(5));
 *   len = pbl_net_tls_recv(s, buf, sizeof(buf), PBL_SEC(5));
 * }
 * pbl_net_tls_close(s);
 * @endcode
 * @{
 */

/**
 * @brief Certificates and key of a session.
 *
 * Each is PEM, its length counting the terminating NUL, or DER. They are read during the
 * handshake only, and need not outlive it.
 */
struct pbl_net_tls_creds {
  /** Trusted CA certificates, which a client checks the server against: required by clients */
  const uint8_t *ca;
  /** Length of @ref ca */
  size_t ca_len;
  /** Own certificate chain, leaf first: required by servers */
  const uint8_t *cert;
  /** Length of @ref cert */
  size_t cert_len;
  /** Private key of the leaf certificate */
  const uint8_t *key;
  /** Length of @ref key */
  size_t key_len;
};

/**
 * @brief Start a TLS session as a client, on a connected stream socket.
 *
 * @param s Socket.
 * @param host Name of the server, checked against its certificate and sent to it (SNI).
 * @param creds CA certificates, and an own certificate and key if the server asks for one.
 * @param timeout How long the handshake may take.
 * @return 0, @c -EINVAL for missing or unreadable credentials, @c -EBUSY for a socket with a
 * session already, @c -ENFILE without a free session, @c -ENOMEM without heap, @c -EACCES for a
 * certificate that does not check out, @c -ECONNABORTED for a handshake that failed otherwise,
 * @c -ECONNRESET if the stream ended, @c -ETIMEDOUT, or an error of pbl_net_send() or
 * pbl_net_recv(). The socket stays open either way.
 */
int pbl_net_tls_connect(int s, const char *host, const struct pbl_net_tls_creds *creds,
                        pbl_timeout_t timeout);

/**
 * @brief Start a TLS session as a server, on a connected stream socket.
 *
 * @param s Socket, as accepted.
 * @param creds Own certificate chain and key.
 * @param timeout How long the handshake may take.
 * @return As pbl_net_tls_connect().
 */
int pbl_net_tls_accept(int s, const struct pbl_net_tls_creds *creds, pbl_timeout_t timeout);

/**
 * @brief Send data on a TLS session.
 *
 * @param s Socket of the session.
 * @param data Data.
 * @param len Length of @p data.
 * @param timeout How long to wait for room.
 * @return Bytes sent, at least one, @c -EBADF for a socket without a session, @c -EAGAIN without
 * room in time, after which the same data has to be sent again, or an error as for
 * pbl_net_tls_connect().
 */
int pbl_net_tls_send(int s, const void *data, size_t len, pbl_timeout_t timeout);

/**
 * @brief Receive data from a TLS session.
 *
 * @param s Socket of the session.
 * @param[out] buf Buffer.
 * @param len Room in @p buf.
 * @param timeout How long to wait for data.
 * @return Bytes received, 0 once the peer has closed the session, @c -EBADF for a socket without a
 * session, @c -EAGAIN for none in time, @c -ECONNRESET if the stream ended without the session
 * closing, @c -ECONNABORTED for a record that does not check out, or an error of pbl_net_recv().
 */
int pbl_net_tls_recv(int s, void *buf, size_t len, pbl_timeout_t timeout);

/**
 * @brief End a TLS session and close its socket.
 *
 * The peer is told the session closes, if the handshake was done.
 *
 * @param s Socket of the session, or a socket without one, which is closed only.
 * @return 0, or an error of pbl_net_close().
 */
int pbl_net_tls_close(int s);

/** @} */
