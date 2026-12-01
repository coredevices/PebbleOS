/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/console/console.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/net/net.h>
#include <pbl/net/socket.h>

#define UP_MS     60000U
#define ECHO_PORT 7U
// Below the network thread, which takes the data in
#define ECHO_PRIO 2U

struct echo {
  enum pbl_net_family family;
  enum pbl_net_sock_type type;
  int s;
  uint32_t echoed;
  uint8_t buf[1500];
};

static struct echo s_echo[] = {
  {.family = PBL_NET_IPV4, .type = PBL_NET_DGRAM},
  {.family = PBL_NET_IPV6, .type = PBL_NET_DGRAM},
  {.family = PBL_NET_IPV4, .type = PBL_NET_STREAM},
  {.family = PBL_NET_IPV6, .type = PBL_NET_STREAM},
};

static void prv_echo_datagrams(struct echo *e) {
  struct pbl_net_sockaddr from;
  int len;

  for (;;) {
    len = pbl_net_recvfrom(e->s, e->buf, sizeof(e->buf), &from, PBL_FOREVER);
    if (len >= 0 && pbl_net_sendto(e->s, e->buf, (size_t)len, &from) >= 0) {
      e->echoed++;
    }
  }
}

// One connection at a time, until its peer ends it
static void prv_echo_streams(struct echo *e) {
  for (;;) {
    int c = pbl_net_accept(e->s, nullptr, PBL_FOREVER);
    int len;

    if (c < 0) {
      continue;
    }

    while ((len = pbl_net_recv(c, e->buf, sizeof(e->buf), PBL_FOREVER)) > 0) {
      for (int off = 0; off < len;) {
        int n = pbl_net_send(c, &e->buf[off], (size_t)(len - off), PBL_FOREVER);

        if (n < 0) {
          len = n;
          break;
        }
        off += n;
        e->echoed += (uint32_t)n;
      }
      if (len < 0) {
        break;
      }
    }

    (void)pbl_net_close(c);
  }
}

static void prv_echo(void *arg) {
  struct echo *e = arg;

  if (e->type == PBL_NET_DGRAM) {
    prv_echo_datagrams(e);
  } else {
    prv_echo_streams(e);
  }
}

static int prv_open(const struct echo *e) {
  int s = pbl_net_socket(e->family, e->type);
  int ret;

  if (s < 0) {
    return s;
  }

  ret =
      pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = (uint8_t)e->family, .port = ECHO_PORT});
  if (ret == 0 && e->type == PBL_NET_STREAM) {
    ret = pbl_net_listen(s, 1);
  }

  return ret == 0 ? s : ret;
}

PBL_THREAD_STACK_DEFINE(s_stack0, 1024);
PBL_THREAD_STACK_DEFINE(s_stack1, 1024);
PBL_THREAD_STACK_DEFINE(s_stack2, 1024);
PBL_THREAD_STACK_DEFINE(s_stack3, 1024);
static uint8_t *const s_stacks[] = {s_stack0, s_stack1, s_stack2, s_stack3};
static struct pbl_thread s_threads[4];
static const char *const s_names[] = {"udp4", "udp6", "tcp4", "tcp6"};

int main(void) {
  int ret;

  ret = pbl_net_init();
  if (ret != 0) {
    printf("net: failed (%d)\n", ret);
    return ret;
  }

  for (size_t i = 0U; i < 4U; i++) {
    s_echo[i].s = prv_open(&s_echo[i]);
    if (s_echo[i].s < 0) {
      printf("net: socket failed (%d)\n", s_echo[i].s);
      return s_echo[i].s;
    }
  }

  for (size_t i = 0U; i < 4U && ret == 0; i++) {
    ret = pbl_thread_create(&s_threads[i], &(struct pbl_thread_attr){
                                             .name = s_names[i],
                                             .entry = prv_echo,
                                             .arg = &s_echo[i],
                                             .prio = ECHO_PRIO,
                                             .privileged = true,
                                             .stack = s_stacks[i],
                                             .stack_size = sizeof(s_stack0),
                                           });
  }
  if (ret != 0) {
    printf("net: threads failed (%d)\n", ret);
    return ret;
  }

  printf("net: echo on port %u, UDP and TCP\n", ECHO_PORT);
  pbl_console_enable_prompt();

  pbl_sleep_ms(UP_MS);

  printf("net: echoed %lu datagrams, %lu bytes over TCP\n",
         (unsigned long)(s_echo[0].echoed + s_echo[1].echoed),
         (unsigned long)(s_echo[2].echoed + s_echo[3].echoed));
  printf("Sample done\n");

  return 0;
}
