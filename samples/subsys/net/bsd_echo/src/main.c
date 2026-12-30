/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/console/console.h>
#include <pbl/kernel/time.h>
#include <pbl/net/net.h>

#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#define UP_MS      60000U
#define ECHO_PORT  "7"
#define MAX_SERVED 4U

static int s_served[MAX_SERVED];
static size_t s_num_served;
static bool s_stream[MAX_SERVED];
// The one connection served at a time
static int s_conn = -1;
static unsigned long s_datagrams;
static unsigned long s_bytes;
static char s_buf[1500];

// A socket for each address to serve on: UDP and TCP, IPv4 and IPv6
static int prv_serve(void) {
  const struct addrinfo hints = {.ai_flags = AI_PASSIVE};
  struct addrinfo *res;
  int ret;

  ret = getaddrinfo(NULL, ECHO_PORT, &hints, &res);
  if (ret != 0) {
    printf("net: %s\n", gai_strerror(ret));
    return -1;
  }

  for (const struct addrinfo *ai = res; ai != NULL && s_num_served < MAX_SERVED; ai = ai->ai_next) {
    int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);

    if (s < 0 || bind(s, ai->ai_addr, ai->ai_addrlen) != 0 ||
        (ai->ai_socktype == SOCK_STREAM && listen(s, 1) != 0)) {
      freeaddrinfo(res);
      return -1;
    }
    s_stream[s_num_served] = ai->ai_socktype == SOCK_STREAM;
    s_served[s_num_served++] = s;
  }
  freeaddrinfo(res);

  return 0;
}

static void prv_echo_datagram(int s) {
  struct sockaddr_storage from;
  socklen_t from_len = sizeof(from);
  ssize_t len = recvfrom(s, s_buf, sizeof(s_buf), 0, (struct sockaddr *)&from, &from_len);

  if (len >= 0 && sendto(s, s_buf, (size_t)len, 0, (struct sockaddr *)&from, from_len) >= 0) {
    s_datagrams++;
  }
}

// What the connection sent, back to it, until its peer ends it
static void prv_echo_stream(void) {
  ssize_t len = recv(s_conn, s_buf, sizeof(s_buf), 0);

  for (ssize_t off = 0; off < len;) {
    ssize_t n = send(s_conn, &s_buf[off], (size_t)(len - off), 0);

    if (n < 0) {
      len = n;
      break;
    }
    off += n;
    s_bytes += (unsigned long)n;
  }

  if (len <= 0) {
    (void)close(s_conn);
    s_conn = -1;
  }
}

int main(void) {
  uint64_t end;
  int ret;

  ret = pbl_net_init();
  if (ret != 0) {
    printf("net: failed (%d)\n", ret);
    return ret;
  }

  if (prv_serve() != 0) {
    printf("net: sockets failed\n");
    return -1;
  }

  printf("net: echo on port %s, UDP and TCP\n", ECHO_PORT);
  pbl_console_enable_prompt();

  end = pbl_uptime_ms() + UP_MS;
  while (pbl_uptime_ms() < end) {
    struct timeval tv = {.tv_sec = 1};
    int max = s_conn;
    fd_set rd;

    FD_ZERO(&rd);
    if (s_conn >= 0) {
      FD_SET(s_conn, &rd);
    }
    for (size_t i = 0U; i < s_num_served; i++) {
      // Connections wait to be accepted while one is served
      if (!s_stream[i] || s_conn < 0) {
        FD_SET(s_served[i], &rd);
        max = s_served[i] > max ? s_served[i] : max;
      }
    }

    if (select(max + 1, &rd, NULL, NULL, &tv) <= 0) {
      continue;
    }

    if (s_conn >= 0 && FD_ISSET(s_conn, &rd)) {
      prv_echo_stream();
    }
    for (size_t i = 0U; i < s_num_served; i++) {
      if (!FD_ISSET(s_served[i], &rd)) {
        continue;
      }
      if (!s_stream[i]) {
        prv_echo_datagram(s_served[i]);
      } else if (s_conn < 0) {
        s_conn = accept(s_served[i], NULL, NULL);
      }
    }
  }

  printf("net: echoed %lu datagrams, %lu bytes over TCP\n", s_datagrams, s_bytes);
  printf("Sample done\n");

  return 0;
}
