/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef __linux__
#define _GNU_SOURCE
#endif

#include "posix_bottom.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <fcntl.h>
#include <poll.h>
#include <posix_host.h>
#include <pthread.h>
#include <unistd.h>

#ifdef __linux__
#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/socket.h>
#endif

#define ETHERTYPE_ECAT 0x88a4
#define FRAME_MAX      1536

static const char *s_ifname;
static int s_fd = -1;
static int s_kick[2] = {-1, -1};
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static struct timespec s_start;

#ifdef __linux__
static int s_ifindex;

static int prv_open(const char *name) {
  struct sockaddr_ll addr = {
    .sll_family = AF_PACKET,
    .sll_protocol = htons(ETHERTYPE_ECAT),
  };
  struct packet_mreq mreq = {.mr_type = PACKET_MR_PROMISC};
  int fd;
  int err;

  s_ifindex = (int)if_nametoindex(name);
  if (s_ifindex == 0) {
    return -1;
  }

  fd = socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, htons(ETHERTYPE_ECAT));
  if (fd < 0) {
    return -1;
  }

  addr.sll_ifindex = s_ifindex;
  if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    goto fail;
  }

  // Frames are taken whatever their destination, as a slave does
  mreq.mr_ifindex = s_ifindex;
  if (setsockopt(fd, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) != 0) {
    goto fail;
  }

  return fd;

fail:
  err = errno;
  close(fd);
  errno = err;
  return -1;
}

// Takes the pending error of the socket
static int prv_error(void) {
  int err = 0;
  socklen_t len = sizeof(err);

  if (getsockopt(s_fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0) {
    return errno;
  }

  return err;
}

static void prv_receive(uint8_t *frame) {
  struct sockaddr_ll from;
  socklen_t from_len = sizeof(from);
  struct sockaddr_ll to = {
    .sll_family = AF_PACKET,
    .sll_protocol = htons(ETHERTYPE_ECAT),
    .sll_ifindex = s_ifindex,
  };
  ssize_t n;
  bool send;

  n = recvfrom(s_fd, frame, FRAME_MAX, MSG_DONTWAIT, (struct sockaddr *)&from, &from_len);
  if (n <= 0 || from.sll_pkttype == PACKET_OUTGOING) {
    return;
  }

  pthread_mutex_lock(&s_lock);
  send = esc_posix_process(frame, (size_t)n);
  pthread_mutex_unlock(&s_lock);

  if (send) {
    (void)sendto(s_fd, frame, (size_t)n, 0, (struct sockaddr *)&to, sizeof(to));
  }
}

static void *prv_thread(void *arg) {
  static uint8_t frame[FRAME_MAX];
  struct pollfd fds[2] = {
    {.fd = s_fd, .events = POLLIN},
    {.fd = s_kick[0], .events = POLLIN},
  };

  for (;;) {
    struct timespec timeout;
    struct timespec *wait = nullptr;
    uint64_t next;

    pthread_mutex_lock(&s_lock);
    next = esc_posix_tick();
    pthread_mutex_unlock(&s_lock);
    esc_posix_ready();

    if (next != UINT64_MAX) {
      const uint64_t now = esc_posix_bottom_time_ns();
      const uint64_t ns = (next > now) ? next - now : 0U;

      timeout.tv_sec = (time_t)(ns / 1000000000U);
      timeout.tv_nsec = (long)(ns % 1000000000U);
      wait = &timeout;
    }

    if (ppoll(fds, 2, wait, nullptr) < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }

    // Down, the interface comes back up on the same socket; deleted, it does not
    if ((fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
      const int err = prv_error();

      if (err == ENETDOWN) {
        fprintf(stderr, "%s: EtherCAT interface down\n", s_ifname);
        continue;
      }
      fprintf(stderr, "%s: EtherCAT interface lost: %s\n", s_ifname,
              strerror((err != 0) ? err : EIO));
      exit(1);
    }

    if ((fds[0].revents & POLLIN) != 0) {
      prv_receive(frame);
    }

    if ((fds[1].revents & POLLIN) != 0) {
      char buf[16];

      (void)read(s_kick[0], buf, sizeof(buf));
    }
  }

  return nullptr;
}

static int prv_start(void) {
  pthread_t tid;

  if (pthread_create(&tid, nullptr, prv_thread, nullptr) != 0) {
    return -1;
  }
  pthread_detach(tid);

  return 0;
}
#else
static int prv_open(const char *name) {
  errno = ENOTSUP;
  return -1;
}

static int prv_start(void) {
  errno = ENOTSUP;
  return -1;
}
#endif

static void prv_init(void) {
  clock_gettime(CLOCK_MONOTONIC, &s_start);

  if (s_ifname == nullptr) {
    return;
  }

  s_fd = prv_open(s_ifname);
  if (s_fd < 0) {
    fprintf(stderr, "%s: cannot open EtherCAT interface: %s\n", s_ifname, strerror(errno));
    exit(1);
  }

  if (pipe(s_kick) != 0) {
    fprintf(stderr, "%s: cannot make a pipe: %s\n", s_ifname, strerror(errno));
    exit(1);
  }
  (void)fcntl(s_kick[0], F_SETFL, O_NONBLOCK);
  (void)fcntl(s_kick[1], F_SETFL, O_NONBLOCK);

  esc_posix_reset();

  if (prv_start() != 0) {
    fprintf(stderr, "%s: cannot start the EtherCAT thread: %s\n", s_ifname, strerror(errno));
    exit(1);
  }
}

bool esc_posix_bottom_attached(void) {
  return s_fd >= 0;
}

void esc_posix_bottom_lock(void) {
  pthread_mutex_lock(&s_lock);
}

void esc_posix_bottom_unlock(void) {
  pthread_mutex_unlock(&s_lock);
}

uint64_t esc_posix_bottom_time_ns(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);

  return (uint64_t)(ts.tv_sec - s_start.tv_sec) * 1000000000U + (uint64_t)ts.tv_nsec -
         (uint64_t)s_start.tv_nsec;
}

void esc_posix_bottom_kick(void) {
  (void)write(s_kick[1], "k", 1);
}

static void prv_set_ifname(const char *value) {
  s_ifname = value;
}

POSIX_HOST_OPTION(.flag = 'E', .arg = "ifname",
                  .help = "be an EtherCAT slave on this network interface (Linux), as the ESC",
                  .set = prv_set_ifname)
POSIX_HOST_HOOK(.init = prv_init)
