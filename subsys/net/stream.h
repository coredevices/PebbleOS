/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/types.h>

// A connected stream socket, with a TLS session or without, and the time its exchange has
struct pbl_net__stream {
  int s;
  bool tls;
  // Whether each wait to send or to receive has the time of the exchange anew
  bool idle;
  pbl_timeout_t timeout;
  // In ticks: UINT64_MAX for no limit
  uint64_t deadline;
};

// Gives the exchange @p timeout from now
void pbl_net__stream_deadline(struct pbl_net__stream *st, pbl_timeout_t timeout);

// The time the exchange has left, or -ETIMEDOUT
int pbl_net__stream_left(const struct pbl_net__stream *st, pbl_timeout_t *left);

// Bytes received, 0 at the end of the stream, -ETIMEDOUT or an error of the socket or the session
int pbl_net__stream_recv(struct pbl_net__stream *st, void *buf, size_t len);

// Sends all of @p data: 0, -ETIMEDOUT or an error of the socket or the session
int pbl_net__stream_send(struct pbl_net__stream *st, const void *data, size_t len);

// Ends the session, if there is one, and closes the socket
int pbl_net__stream_close(struct pbl_net__stream *st);
