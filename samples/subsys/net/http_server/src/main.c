/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/console/console.h>
#include <pbl/kernel/thread.h>
#include <pbl/kernel/time.h>
#include <pbl/net/http.h>
#include <pbl/net/net.h>
#include <pbl/net/socket.h>
#include <pbl/util/size.h>

// Below the network thread, which takes the data in
#define SERVER_PRIO 2U

// A certificate for pebbleos.local and its key, made for this sample only: anyone has the key
static const uint8_t s_cert[] = {
#embed "../cert.pem"
  , 0
};

static const uint8_t s_key[] = {
#embed "../key.pem"
  , 0
};

static const struct pbl_net_tls_creds s_creds = {
  .cert = s_cert,
  .cert_len = sizeof(s_cert),
  .key = s_key,
  .key_len = sizeof(s_key),
};

static uint32_t s_served;

static int prv_handler(struct pbl_net_http_conn *c, const struct pbl_net_http_req *req,
                       void *user) {
  const char *scheme = user;
  char page[160];
  int len;

  if (strcmp(req->path, "/") != 0) {
    printf("net: %s %s %s: not found\n", scheme, req->method, req->path);
    return -ENOENT;
  }
  if (strcmp(req->method, "GET") != 0 && strcmp(req->method, "HEAD") != 0) {
    return -EOPNOTSUPP;
  }

  s_served++;
  len = snprintf(page, sizeof(page),
                 "<!DOCTYPE html>\n<title>PebbleOS</title>\n"
                 "<p>Up %" PRIu64 " s, %" PRIu32 " pages served, this one over %s.</p>\n",
                 pbl_uptime_ms() / 1000U, s_served, scheme);
  printf("net: %s %s %s\n", scheme, req->method, req->path);

  return pbl_net_http_respond(c, 200, "text/html", page, (size_t)len);
}

static const struct pbl_net_http_server s_http = {.handler = prv_handler, .user = "HTTP"};
static const struct pbl_net_http_server s_https = {
  .handler = prv_handler,
  .user = "HTTPS",
  .tls = &s_creds,
};

static struct {
  enum pbl_net_family family;
  uint16_t port;
  const struct pbl_net_http_server *srv;
  int s;
} s_listeners[] = {
  {PBL_NET_IPV4, 80U, &s_http},
  {PBL_NET_IPV6, 80U, &s_http},
  {PBL_NET_IPV4, 443U, &s_https},
  {PBL_NET_IPV6, 443U, &s_https},
};

static int prv_listen(size_t i) {
  int s = pbl_net_socket(s_listeners[i].family, PBL_NET_STREAM);
  int ret;

  if (s < 0) {
    return s;
  }

  ret = pbl_net_bind(s, &(struct pbl_net_sockaddr){
                          .family = (uint8_t)s_listeners[i].family,
                          .port = s_listeners[i].port,
                        });
  if (ret == 0) {
    ret = pbl_net_listen(s, 2);
  }
  s_listeners[i].s = s;

  return ret;
}

// One connection at a time, from any listener
static void prv_serve(void *arg) {
  struct pbl_net_pollfd fds[PBL_ARRAY_SIZE(s_listeners)];

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_listeners); i++) {
    fds[i] = (struct pbl_net_pollfd){.fd = s_listeners[i].s, .events = PBL_NET_POLLIN};
  }

  for (;;) {
    (void)pbl_net_poll(fds, PBL_ARRAY_SIZE(fds), PBL_FOREVER);

    for (size_t i = 0U; i < PBL_ARRAY_SIZE(fds); i++) {
      int ret, s;

      if (fds[i].revents == 0U) {
        continue;
      }
      s = pbl_net_accept(s_listeners[i].s, nullptr, PBL_NO_WAIT);
      if (s < 0) {
        continue;
      }
      ret = pbl_net_http_serve_conn(s, s_listeners[i].srv);
      if (ret != 0) {
        printf("net: serving failed (%d)\n", ret);
      }
    }
  }
}

PBL_THREAD_STACK_DEFINE(s_stack, 8192);
static struct pbl_thread s_thread;

int main(void) {
  int ret;

  ret = pbl_net_init();
  if (ret != 0) {
    printf("net: init failed (%d)\n", ret);
    return ret;
  }

  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_listeners) && ret == 0; i++) {
    ret = prv_listen(i);
  }
  if (ret == 0) {
    ret = pbl_thread_create(&s_thread, &(struct pbl_thread_attr){
                                         .name = "http",
                                         .entry = prv_serve,
                                         .prio = SERVER_PRIO,
                                         .privileged = true,
                                         .stack = s_stack,
                                         .stack_size = sizeof(s_stack),
                                       });
  }
  if (ret != 0) {
    printf("net: server failed (%d)\n", ret);
    return ret;
  }

  printf("net: serving HTTP on port 80 and HTTPS on port 443\n");
  pbl_console_enable_prompt();

  return 0;
}
