/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "socketcan_bottom.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fcntl.h>
#include <poll.h>
#include <posix_host.h>
#include <pthread.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#endif

#define QUEUE_LEN 64

static const char *s_ifname;
static int s_fd = -1;
static int s_kick[2] = {-1, -1};

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static struct socketcan_frame s_queue[QUEUE_LEN];
static size_t s_head;
static size_t s_count;

#ifdef __linux__
static int prv_open(const char *name) {
  struct sockaddr_can addr = {.can_family = AF_CAN};
  struct ifreq ifr = {0};
  int fd;

  fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
  if (fd < 0) {
    return -1;
  }

  strncpy(ifr.ifr_name, name, IFNAMSIZ - 1);
  if (ioctl(fd, SIOCGIFINDEX, &ifr) != 0) {
    int err = errno;

    close(fd);
    errno = err;
    return -1;
  }

  addr.can_ifindex = ifr.ifr_ifindex;
  if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    int err = errno;

    close(fd);
    errno = err;
    return -1;
  }

  return fd;
}

static bool prv_read(struct socketcan_frame *f) {
  struct canfd_frame cf;
  ssize_t n;

  n = read(s_fd, &cf, sizeof(cf));
  if (n != CAN_MTU && n != CANFD_MTU) {
    return false;
  }

  memset(f, 0, sizeof(*f));
  if ((cf.can_id & CAN_EFF_FLAG) != 0U) {
    f->flags |= SOCKETCAN_FRAME_IDE;
    f->id = cf.can_id & CAN_EFF_MASK;
  } else {
    f->id = cf.can_id & CAN_SFF_MASK;
  }
  if ((cf.can_id & CAN_RTR_FLAG) != 0U) {
    f->flags |= SOCKETCAN_FRAME_RTR;
  }
  if (n == CANFD_MTU) {
    f->flags |= SOCKETCAN_FRAME_FDF;
    f->flags |= ((cf.flags & CANFD_BRS) != 0U) ? SOCKETCAN_FRAME_BRS : 0;
    f->flags |= ((cf.flags & CANFD_ESI) != 0U) ? SOCKETCAN_FRAME_ESI : 0;
  }
  f->len = cf.len;
  memcpy(f->data, cf.data, cf.len);

  return true;
}

int socketcan_bottom_send(const struct socketcan_frame *f) {
  struct canfd_frame cf = {0};
  size_t mtu = ((f->flags & SOCKETCAN_FRAME_FDF) != 0) ? CANFD_MTU : CAN_MTU;
  ssize_t n;

  cf.can_id = f->id;
  if ((f->flags & SOCKETCAN_FRAME_IDE) != 0) {
    cf.can_id |= CAN_EFF_FLAG;
  }
  if ((f->flags & SOCKETCAN_FRAME_RTR) != 0) {
    cf.can_id |= CAN_RTR_FLAG;
  }
  if ((f->flags & SOCKETCAN_FRAME_BRS) != 0) {
    cf.flags |= CANFD_BRS;
  }
  cf.len = f->len;
  memcpy(cf.data, f->data, f->len);

  do {
    n = write(s_fd, &cf, mtu);
  } while (n < 0 && errno == EINTR);

  return (n == (ssize_t)mtu) ? 0 : -1;
}

int socketcan_bottom_setup(bool fd) {
  int on = fd ? 1 : 0;

  return (setsockopt(s_fd, SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &on, sizeof(on)) == 0) ? 0 : -1;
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
#else
static int prv_open(const char *name) {
  errno = ENOTSUP;
  return -1;
}

static bool prv_read(struct socketcan_frame *f) {
  return false;
}

int socketcan_bottom_send(const struct socketcan_frame *f) {
  return -1;
}

int socketcan_bottom_setup(bool fd) {
  return -1;
}

static int prv_error(void) {
  return EIO;
}
#endif

static void *prv_thread(void *arg) {
  struct pollfd fds[2] = {
    {.fd = s_fd, .events = POLLIN},
    {.fd = s_kick[0], .events = POLLIN},
  };

  for (;;) {
    bool ready = false;

    if (poll(fds, 2, -1) < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }

    // Down, the interface comes back up on the same socket; deleted, it does not
    if ((fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
      const int err = prv_error();

      if (err == ENETDOWN) {
        fprintf(stderr, "%s: CAN interface down\n", s_ifname);
        continue;
      }
      fprintf(stderr, "%s: CAN interface lost: %s\n", s_ifname, strerror((err != 0) ? err : EIO));
      exit(1);
    }

    if ((fds[0].revents & POLLIN) != 0) {
      struct socketcan_frame f;

      if (prv_read(&f)) {
        pthread_mutex_lock(&s_lock);
        if (s_count < QUEUE_LEN) {
          s_queue[(s_head + s_count) % QUEUE_LEN] = f;
          s_count++;
        }
        pthread_mutex_unlock(&s_lock);
        ready = true;
      }
    }

    if ((fds[1].revents & POLLIN) != 0) {
      char buf[16];

      (void)read(s_kick[0], buf, sizeof(buf));
      ready = true;
    }

    if (ready) {
      socketcan_ready();
    }
  }

  return nullptr;
}

static void prv_init(void) {
  pthread_t tid;

  if (s_ifname == nullptr) {
    return;
  }

  s_fd = prv_open(s_ifname);
  if (s_fd < 0) {
    fprintf(stderr, "%s: cannot open CAN interface: %s\n", s_ifname, strerror(errno));
    exit(1);
  }

  if (pipe(s_kick) != 0) {
    fprintf(stderr, "%s: cannot make a pipe: %s\n", s_ifname, strerror(errno));
    exit(1);
  }
  (void)fcntl(s_kick[0], F_SETFL, O_NONBLOCK);
  (void)fcntl(s_kick[1], F_SETFL, O_NONBLOCK);

  pthread_create(&tid, nullptr, prv_thread, nullptr);
  pthread_detach(tid);
}

bool socketcan_bottom_attached(void) {
  return s_fd >= 0;
}

void socketcan_bottom_flush(void) {
  pthread_mutex_lock(&s_lock);
  s_head = 0;
  s_count = 0;
  pthread_mutex_unlock(&s_lock);
}

int socketcan_bottom_loop(const struct socketcan_frame *frame) {
  int ret = -1;

  pthread_mutex_lock(&s_lock);
  if (s_count < QUEUE_LEN) {
    s_queue[(s_head + s_count) % QUEUE_LEN] = *frame;
    s_count++;
    ret = 0;
  }
  pthread_mutex_unlock(&s_lock);

  return ret;
}

int socketcan_bottom_recv(struct socketcan_frame *frame) {
  int ret = 0;

  pthread_mutex_lock(&s_lock);
  if (s_count > 0) {
    *frame = s_queue[s_head];
    s_head = (s_head + 1) % QUEUE_LEN;
    s_count--;
    ret = 1;
  }
  pthread_mutex_unlock(&s_lock);

  return ret;
}

void socketcan_bottom_kick(void) {
  (void)write(s_kick[1], "k", 1);
}

static void prv_set_ifname(const char *value) {
  s_ifname = value;
}

POSIX_HOST_OPTION(.flag = 'n', .arg = "ifname",
                  .help = "join this SocketCAN interface, e.g. vcan0, as the CAN controller",
                  .set = prv_set_ifname)
POSIX_HOST_HOOK(.init = prv_init)
