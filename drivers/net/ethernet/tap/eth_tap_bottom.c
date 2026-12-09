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

struct tap {
  const char *ifname;
  int fd;
  pthread_mutex_t lock;
  struct frame queue[QUEUE_LEN];
  size_t head;
  size_t count;
};

static struct tap s_taps[ETH_TAP_MAX] = {
  [0 ... ETH_TAP_MAX - 1] = {.fd = -1, .lock = PTHREAD_MUTEX_INITIALIZER},
};
static int s_num_ifnames;

// Locally administered, so two instances on different interfaces differ
static void prv_derive_addr(int idx, const char *name) {
  uint64_t h = 0xcbf29ce484222325ULL;

  for (const char *p = name; *p != '\0'; p++) {
    h = (h ^ (uint8_t)*p) * 0x100000001b3ULL;
  }

  eth_tap_addr[idx][0] = 0x02;
  for (int i = 1; i < ETH_TAP_ADDR_LEN; i++) {
    eth_tap_addr[idx][i] = (uint8_t)(h >> (8 * i));
  }
}

static void *prv_rx_thread(void *arg) {
  struct tap *t = arg;
  uint8_t buf[FRAME_MAX + 1];
  ssize_t n;

  while ((n = read(t->fd, buf, sizeof(buf))) >= 0 || errno == EINTR) {
    bool report;

    if (n < FRAME_MIN || n > FRAME_MAX) {
      continue;
    }

    pthread_mutex_lock(&t->lock);
    report = t->count == 0;
    if (t->count == QUEUE_LEN) {
      pthread_mutex_unlock(&t->lock);
      continue;
    }
    struct frame *f = &t->queue[(t->head + t->count) % QUEUE_LEN];
    f->len = (uint16_t)n;
    memcpy(f->data, buf, (size_t)n);
    t->count++;
    pthread_mutex_unlock(&t->lock);

    if (report) {
      eth_tap_rx_ready((int)(t - s_taps));
    }
  }

  fprintf(stderr, "%s: %s\n", t->ifname, strerror(errno));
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
  for (int i = 0; i < ETH_TAP_MAX; i++) {
    struct tap *t = &s_taps[i];
    // Without an interface, an address of its own all the same
    const char fallback[] = {(char)('0' + i), '\0'};
    pthread_t tid;

    prv_derive_addr(i, t->ifname != nullptr ? t->ifname : fallback);
    if (t->ifname == nullptr) {
      continue;
    }

    t->fd = prv_open(t->ifname);
    if (t->fd < 0) {
      fprintf(stderr, "%s: cannot open TAP interface: %s\n", t->ifname, strerror(errno));
      exit(1);
    }

    pthread_create(&tid, nullptr, prv_rx_thread, t);
    pthread_detach(tid);
  }
}

bool eth_tap_bottom_attached(int idx) {
  return s_taps[idx].fd >= 0;
}

void eth_tap_bottom_flush(int idx) {
  struct tap *t = &s_taps[idx];

  pthread_mutex_lock(&t->lock);
  t->head = 0;
  t->count = 0;
  pthread_mutex_unlock(&t->lock);
}

int eth_tap_bottom_recv(int idx, void *buf, size_t len) {
  struct tap *t = &s_taps[idx];
  int ret;

  pthread_mutex_lock(&t->lock);
  if (t->count == 0) {
    pthread_mutex_unlock(&t->lock);
    return ETH_TAP_NONE;
  }

  const struct frame *f = &t->queue[t->head];
  if (f->len > len) {
    ret = ETH_TAP_TOO_BIG;
  } else {
    memcpy(buf, f->data, f->len);
    ret = f->len;
  }
  t->head = (t->head + 1) % QUEUE_LEN;
  t->count--;
  pthread_mutex_unlock(&t->lock);

  return ret;
}

int eth_tap_bottom_send(int idx, const void *buf, size_t len) {
  ssize_t n;

  do {
    n = write(s_taps[idx].fd, buf, len);
  } while (n < 0 && errno == EINTR);

  return n == (ssize_t)len ? 0 : -1;
}

static void prv_set_ifname(const char *value) {
  if (s_num_ifnames == ETH_TAP_MAX) {
    fprintf(stderr, "%s: more TAP interfaces than controllers\n", value);
    exit(1);
  }

  s_taps[s_num_ifnames++].ifname = value;
}

POSIX_HOST_OPTION(.flag = 'e', .arg = "ifname",
                  .help =
                      "attach an Ethernet controller to this TAP interface (Linux), the first "
                      "given to the first controller",
                  .set = prv_set_ifname)
POSIX_HOST_HOOK(.init = prv_init)
