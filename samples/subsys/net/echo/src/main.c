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
// Below the network thread, which takes the datagrams in
#define ECHO_PRIO 2U

struct echo {
  int s;
  uint32_t echoed;
  uint8_t buf[1500];
};

static struct echo s_echo[2];

// Each family on a thread of its own, waiting for datagrams in turn
static void prv_echo(void *arg) {
  struct echo *e = arg;
  struct pbl_net_sockaddr from;
  int len;

  for (;;) {
    len = pbl_net_recvfrom(e->s, e->buf, sizeof(e->buf), &from, PBL_FOREVER);
    if (len >= 0 && pbl_net_sendto(e->s, e->buf, (size_t)len, &from) == 0) {
      e->echoed++;
    }
  }
}

static int prv_open(enum pbl_net_family family) {
  int s = pbl_net_socket(family, PBL_NET_DGRAM);
  int ret;

  if (s < 0) {
    return s;
  }

  ret = pbl_net_bind(s, &(struct pbl_net_sockaddr){.family = (uint8_t)family, .port = ECHO_PORT});

  return ret == 0 ? s : ret;
}

PBL_THREAD_STACK_DEFINE(s_stack4, 1024);
PBL_THREAD_STACK_DEFINE(s_stack6, 1024);
static uint8_t *const s_stacks[2] = {s_stack4, s_stack6};
static struct pbl_thread s_threads[2];

int main(void) {
  int ret;

  ret = pbl_net_init();
  if (ret != 0) {
    printf("net: failed (%d)\n", ret);
    return ret;
  }

  s_echo[0].s = prv_open(PBL_NET_IPV4);
  s_echo[1].s = prv_open(PBL_NET_IPV6);
  if (s_echo[0].s < 0 || s_echo[1].s < 0) {
    printf("net: sockets failed (%d, %d)\n", s_echo[0].s, s_echo[1].s);
    return -1;
  }

  for (size_t i = 0U; i < 2U && ret == 0; i++) {
    ret = pbl_thread_create(&s_threads[i], &(struct pbl_thread_attr){
                                             .name = i == 0U ? "echo4" : "echo6",
                                             .entry = prv_echo,
                                             .arg = &s_echo[i],
                                             .prio = ECHO_PRIO,
                                             .privileged = true,
                                             .stack = s_stacks[i],
                                             .stack_size = sizeof(s_stack4),
                                           });
  }
  if (ret != 0) {
    printf("net: threads failed (%d)\n", ret);
    return ret;
  }

  printf("net: echo on port %u\n", ECHO_PORT);
  pbl_console_enable_prompt();

  pbl_sleep_ms(UP_MS);

  printf("net: echoed %lu datagrams\n", (unsigned long)(s_echo[0].echoed + s_echo[1].echoed));
  printf("Sample done\n");

  return 0;
}
