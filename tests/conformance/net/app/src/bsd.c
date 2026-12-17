/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "bsd.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

// Services written for the BSD API alone, on a thread of their own: an echo service over UDP and
// TCP, and commands, as datagrams, that have it connect to a host and tell how that went

#define PORT       "5007"
#define MAX_CONNS  2
#define TIMEOUT_S  3
#define QUIET_MS   300
#define REPLY_ROOM 512U

static int s_conns[MAX_CONNS] = {-1, -1};

static int prv_serve(int family, int type) {
  const struct addrinfo hints = {.ai_family = family, .ai_socktype = type, .ai_flags = AI_PASSIVE};
  struct addrinfo *res;
  int one = 1;
  int s;

  if (getaddrinfo(NULL, PORT, &hints, &res) != 0) {
    return -1;
  }

  s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (s >= 0 && (setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) != 0 ||
                 bind(s, res->ai_addr, res->ai_addrlen) != 0 ||
                 (type == SOCK_STREAM && listen(s, MAX_CONNS) != 0))) {
    (void)close(s);
    s = -1;
  }
  freeaddrinfo(res);

  return s;
}

// Opens a connection to @p host, waiting for it or, with @p nonblock, for the socket to be ready
static int prv_connect(const char *host, const char *port, bool nonblock, int *error) {
  const struct addrinfo hints = {.ai_socktype = SOCK_STREAM};
  const struct timeval tv = {.tv_sec = TIMEOUT_S};
  struct addrinfo *res;
  int s = -1;
  int ret;

  ret = getaddrinfo(host, port, &hints, &res);
  if (ret != 0) {
    *error = -ret;
    return -1;
  }

  for (const struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
    s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (s < 0) {
      *error = errno;
      break;
    }

    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    if (!nonblock) {
      ret = connect(s, ai->ai_addr, ai->ai_addrlen);
    } else {
      struct timeval wait = tv;
      socklen_t len = sizeof(ret);
      fd_set wr;

      (void)fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
      ret = connect(s, ai->ai_addr, ai->ai_addrlen);
      if (ret != 0 && errno == EINPROGRESS) {
        FD_ZERO(&wr);
        FD_SET(s, &wr);
        if (select(s + 1, NULL, &wr, NULL, &wait) != 1) {
          errno = ETIMEDOUT;
        } else if (getsockopt(s, SOL_SOCKET, SO_ERROR, &ret, &len) == 0 && ret != 0) {
          errno = ret;
          ret = -1;
        }
      }
      (void)fcntl(s, F_SETFL, fcntl(s, F_GETFL) & ~O_NONBLOCK);
    }

    if (ret == 0) {
      break;
    }

    *error = errno;
    (void)close(s);
    s = -1;
  }
  freeaddrinfo(res);

  return s;
}

// "connect HOST PORT TEXT" and "nbconnect HOST PORT TEXT" send the text and answer with the peer
// and what came back until the end of the stream; "quiet HOST PORT" tells how a receive that
// waits a while for nothing ends
static size_t prv_command(char *cmd, char *reply) {
  bool quiet = strncmp(cmd, "quiet ", 6) == 0;
  bool nonblock = strncmp(cmd, "nbconnect ", 10) == 0;
  char *host = strchr(cmd, ' ') + 1;
  char *port = strchr(host, ' ');
  char *text = port != NULL ? strchr(port + 1, ' ') : NULL;
  struct sockaddr_storage peer;
  socklen_t peer_len = sizeof(peer);
  char name[INET6_ADDRSTRLEN] = "?";
  size_t len;
  int error = 0;
  int s;

  if (port == NULL || (text == NULL && !quiet)) {
    return (size_t)snprintf(reply, REPLY_ROOM, "usage");
  }
  *port++ = '\0';
  if (text != NULL) {
    *text++ = '\0';
  }

  s = prv_connect(host, port, nonblock, &error);
  if (s < 0) {
    return (size_t)snprintf(reply, REPLY_ROOM, error < 0 ? "gai %s" : "error %s",
                            error < 0 ? gai_strerror(-error) : strerror(error));
  }

  if (quiet) {
    const struct timeval tv = {.tv_usec = QUIET_MS * 1000};
    ssize_t n;

    (void)setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    n = recv(s, reply, 1U, 0);
    error = errno;
    (void)close(s);

    return (size_t)snprintf(reply, REPLY_ROOM, "quiet %d %s", (int)n,
                            n < 0 && error == EAGAIN ? "EAGAIN" : "other");
  }

  if (getpeername(s, (struct sockaddr *)&peer, &peer_len) == 0) {
    if (peer.ss_family == AF_INET) {
      (void)inet_ntop(AF_INET, &((struct sockaddr_in *)&peer)->sin_addr, name, sizeof(name));
    } else {
      (void)inet_ntop(AF_INET6, &((struct sockaddr_in6 *)&peer)->sin6_addr, name, sizeof(name));
    }
  }
  len = (size_t)snprintf(reply, REPLY_ROOM, "ok %s ", name);

  if (send(s, text, strlen(text), 0) != (ssize_t)strlen(text) || shutdown(s, SHUT_WR) != 0) {
    len = (size_t)snprintf(reply, REPLY_ROOM, "error %s", strerror(errno));
  } else {
    ssize_t n;

    while (len < REPLY_ROOM && (n = recv(s, &reply[len], REPLY_ROOM - len, 0)) > 0) {
      len += (size_t)n;
    }
  }
  (void)close(s);

  return len;
}

static void prv_datagram(int s) {
  static char buf[REPLY_ROOM];
  static char reply[REPLY_ROOM];
  struct sockaddr_storage from;
  socklen_t from_len = sizeof(from);
  ssize_t n = recvfrom(s, buf, sizeof(buf) - 1U, 0, (struct sockaddr *)&from, &from_len);

  if (n < 0) {
    return;
  }
  buf[n] = '\0';

  if (strncmp(buf, "connect ", 8) == 0 || strncmp(buf, "nbconnect ", 10) == 0 ||
      strncmp(buf, "quiet ", 6) == 0) {
    n = (ssize_t)prv_command(buf, reply);
    (void)sendto(s, reply, (size_t)n, 0, (struct sockaddr *)&from, from_len);
  } else {
    (void)sendto(s, buf, (size_t)n, 0, (struct sockaddr *)&from, from_len);
  }
}

static int *prv_free_conn(void) {
  for (size_t i = 0U; i < MAX_CONNS; i++) {
    if (s_conns[i] < 0) {
      return &s_conns[i];
    }
  }

  return NULL;
}

// Connections wait in the backlog while every place is taken
static void prv_accept(int l) {
  int *conn = prv_free_conn();
  int one = 1;
  int s;

  if (conn == NULL) {
    return;
  }

  s = accept(l, NULL, NULL);
  if (s < 0) {
    return;
  }

  (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  *conn = s;
}

static void prv_echo(int *conn) {
  static char buf[1024];
  ssize_t n = recv(*conn, buf, sizeof(buf), 0);
  ssize_t sent = 0;

  while (n > 0 && sent < n) {
    ssize_t ret = send(*conn, &buf[sent], (size_t)(n - sent), 0);

    if (ret < 0) {
      n = -1;
      break;
    }
    sent += ret;
  }

  if (n <= 0) {
    (void)close(*conn);
    *conn = -1;
  }
}

void bsd_run(void) {
  int udp = prv_serve(AF_INET, SOCK_DGRAM);
  int listeners[] = {prv_serve(AF_INET, SOCK_STREAM), prv_serve(AF_INET6, SOCK_STREAM)};

  if (udp < 0 || listeners[0] < 0 || listeners[1] < 0) {
    printf("bsd: services failed (%s)\n", strerror(errno));
    return;
  }
  printf("bsd: ready\n");

  for (;;) {
    struct timeval tv = {.tv_sec = 1};
    int max = udp;
    fd_set rd;

    FD_ZERO(&rd);
    FD_SET(udp, &rd);
    for (size_t i = 0U; i < sizeof(listeners) / sizeof(listeners[0]) && prv_free_conn() != NULL;
         i++) {
      FD_SET(listeners[i], &rd);
      max = listeners[i] > max ? listeners[i] : max;
    }
    for (size_t i = 0U; i < MAX_CONNS; i++) {
      if (s_conns[i] >= 0) {
        FD_SET(s_conns[i], &rd);
        max = s_conns[i] > max ? s_conns[i] : max;
      }
    }

    if (select(max + 1, &rd, NULL, NULL, &tv) <= 0) {
      continue;
    }

    if (FD_ISSET(udp, &rd)) {
      prv_datagram(udp);
    }
    for (size_t i = 0U; i < sizeof(listeners) / sizeof(listeners[0]); i++) {
      if (FD_ISSET(listeners[i], &rd)) {
        prv_accept(listeners[i]);
      }
    }
    for (size_t i = 0U; i < MAX_CONNS; i++) {
      if (s_conns[i] >= 0 && FD_ISSET(s_conns[i], &rd)) {
        prv_echo(&s_conns[i]);
      }
    }
  }
}
