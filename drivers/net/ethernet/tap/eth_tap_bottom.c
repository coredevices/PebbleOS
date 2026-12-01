/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "eth_tap_bottom.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fcntl.h>
#include <posix_host.h>
#include <pthread.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/if.h>
#include <linux/if_tun.h>
#include <sys/ioctl.h>
#endif

#define QUEUE_LEN 32
#define FRAME_MAX 1514
#define FRAME_MIN 14

struct frame {
  uint16_t len;
  uint8_t data[FRAME_MAX];
};

static const char *s_ifname;
static int s_fd = -1;

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static struct frame s_queue[QUEUE_LEN];
static size_t s_head;
static size_t s_count;

// Locally administered, so two instances on different interfaces differ
static void prv_derive_addr(const char *name) {
  uint64_t h = 0xcbf29ce484222325ULL;

  for (const char *p = name; *p != '\0'; p++) {
    h = (h ^ (uint8_t)*p) * 0x100000001b3ULL;
  }

  eth_tap_addr[0] = 0x02;
  for (int i = 1; i < ETH_TAP_ADDR_LEN; i++) {
    eth_tap_addr[i] = (uint8_t)(h >> (8 * i));
  }
}

static void *prv_rx_thread(void *arg) {
  uint8_t buf[FRAME_MAX + 1];
  ssize_t n;

  while ((n = read(s_fd, buf, sizeof(buf))) >= 0 || errno == EINTR) {
    bool report;

    if (n < FRAME_MIN || n > FRAME_MAX) {
      continue;
    }

    pthread_mutex_lock(&s_lock);
    report = s_count == 0;
    if (s_count == QUEUE_LEN) {
      pthread_mutex_unlock(&s_lock);
      continue;
    }
    struct frame *f = &s_queue[(s_head + s_count) % QUEUE_LEN];
    f->len = (uint16_t)n;
    memcpy(f->data, buf, (size_t)n);
    s_count++;
    pthread_mutex_unlock(&s_lock);

    if (report) {
      eth_tap_rx_ready();
    }
  }

  fprintf(stderr, "%s: %s\n", s_ifname, strerror(errno));
  return nullptr;
}

#ifdef __linux__
static int prv_open(const char *name) {
  struct ifreq ifr = {.ifr_flags = IFF_TAP | IFF_NO_PI};
  int fd;

  if (strlen(name) >= sizeof(ifr.ifr_name)) {
    errno = ENAMETOOLONG;
    return -1;
  }
  strcpy(ifr.ifr_name, name);

  fd = open("/dev/net/tun", O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    return -1;
  }

  if (ioctl(fd, TUNSETIFF, &ifr) != 0) {
    int err = errno;

    close(fd);
    errno = err;
    return -1;
  }

  return fd;
}
#else
static int prv_open(const char *name) {
  errno = ENOTSUP;
  return -1;
}
#endif

static void prv_init(void) {
  pthread_t tid;

  prv_derive_addr(s_ifname != nullptr ? s_ifname : "");
  if (s_ifname == nullptr) {
    return;
  }

  s_fd = prv_open(s_ifname);
  if (s_fd < 0) {
    fprintf(stderr, "%s: cannot open TAP interface: %s\n", s_ifname, strerror(errno));
    exit(1);
  }

  pthread_create(&tid, nullptr, prv_rx_thread, nullptr);
  pthread_detach(tid);
}

bool eth_tap_bottom_attached(void) {
  return s_fd >= 0;
}

void eth_tap_bottom_flush(void) {
  pthread_mutex_lock(&s_lock);
  s_head = 0;
  s_count = 0;
  pthread_mutex_unlock(&s_lock);
}

int eth_tap_bottom_recv(void *buf, size_t len) {
  int ret;

  pthread_mutex_lock(&s_lock);
  if (s_count == 0) {
    pthread_mutex_unlock(&s_lock);
    return ETH_TAP_NONE;
  }

  const struct frame *f = &s_queue[s_head];
  if (f->len > len) {
    ret = ETH_TAP_TOO_BIG;
  } else {
    memcpy(buf, f->data, f->len);
    ret = f->len;
  }
  s_head = (s_head + 1) % QUEUE_LEN;
  s_count--;
  pthread_mutex_unlock(&s_lock);

  return ret;
}

int eth_tap_bottom_send(const void *buf, size_t len) {
  ssize_t n;

  do {
    n = write(s_fd, buf, len);
  } while (n < 0 && errno == EINTR);

  return n == (ssize_t)len ? 0 : -1;
}

static void prv_set_ifname(const char *value) {
  s_ifname = value;
}

POSIX_HOST_OPTION(.flag = 'e', .arg = "ifname",
                  .help = "attach the Ethernet controller to this TAP interface (Linux)",
                  .set = prv_set_ifname)
POSIX_HOST_HOOK(.init = prv_init)
