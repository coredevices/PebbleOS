/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "wifi_nl80211_bottom.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <netlink/genl/ctrl.h>
#include <netlink/genl/genl.h>
#include <poll.h>
#include <posix_host.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define EVENT_QUEUE_LEN 64
#define FRAME_QUEUE_LEN 64
#define ETH_FRAME_MAX   1514
#define ETH_FRAME_MIN   14

struct frame {
  uint16_t len;
  uint8_t data[ETH_FRAME_MAX];
};

static const char *s_ifname;

static pthread_mutex_t s_ev_lock = PTHREAD_MUTEX_INITIALIZER;
static struct wifi_nl_event s_events[EVENT_QUEUE_LEN];
static size_t s_ev_head;
static size_t s_ev_count;

static pthread_mutex_t s_rx_lock = PTHREAD_MUTEX_INITIALIZER;
static struct frame s_frames[FRAME_QUEUE_LEN];
static size_t s_rx_head;
static size_t s_rx_count;
static bool s_up;
static bool s_ap;

static void prv_queue_event(const struct wifi_nl_event *ev) {
  bool report;

  pthread_mutex_lock(&s_ev_lock);
  report = s_ev_count == 0;
  if (s_ev_count == EVENT_QUEUE_LEN) {
    pthread_mutex_unlock(&s_ev_lock);
    fprintf(stderr, "%s: event dropped\n", s_ifname);
    return;
  }
  s_events[(s_ev_head + s_ev_count) % EVENT_QUEUE_LEN] = *ev;
  s_ev_count++;
  pthread_mutex_unlock(&s_ev_lock);

  if (report) {
    wifi_nl_event_ready();
  }
}

int wifi_nl_bottom_next_event(struct wifi_nl_event *ev) {
  pthread_mutex_lock(&s_ev_lock);
  if (s_ev_count == 0) {
    pthread_mutex_unlock(&s_ev_lock);
    return WIFI_NL_NONE;
  }
  *ev = s_events[s_ev_head];
  s_ev_head = (s_ev_head + 1) % EVENT_QUEUE_LEN;
  s_ev_count--;
  pthread_mutex_unlock(&s_ev_lock);

  return 0;
}

int wifi_nl_bottom_recv(void *buf, size_t len) {
  int ret;

  pthread_mutex_lock(&s_rx_lock);
  if (s_rx_count == 0) {
    pthread_mutex_unlock(&s_rx_lock);
    return WIFI_NL_NONE;
  }

  const struct frame *f = &s_frames[s_rx_head];
  if (f->len > len) {
    ret = WIFI_NL_TOO_BIG;
  } else {
    memcpy(buf, f->data, f->len);
    ret = f->len;
  }
  s_rx_head = (s_rx_head + 1) % FRAME_QUEUE_LEN;
  s_rx_count--;
  pthread_mutex_unlock(&s_rx_lock);

  return ret;
}

#define FRAME_TYPE_ACTION 0x00d0
#define FREQS_MAX         128
#define HT_CAPS_LEN       26

static int s_ifindex;
static int s_family;
static int s_pkt_fd = -1;
static struct nl_sock *s_cmd;
static struct nl_sock *s_events_sock;
static struct nl_sock *s_mgmt;
static pthread_mutex_t s_cmd_lock = PTHREAD_MUTEX_INITIALIZER;
static uint16_t s_freqs[FREQS_MAX];
static size_t s_num_freqs;

static void prv_queue_frame(const uint8_t *buf, size_t len) {
  bool report;

  pthread_mutex_lock(&s_rx_lock);
  if (!s_up || s_rx_count == FRAME_QUEUE_LEN) {
    pthread_mutex_unlock(&s_rx_lock);
    return;
  }
  report = s_rx_count == 0;
  struct frame *f = &s_frames[(s_rx_head + s_rx_count) % FRAME_QUEUE_LEN];
  f->len = (uint16_t)len;
  memcpy(f->data, buf, len);
  s_rx_count++;
  pthread_mutex_unlock(&s_rx_lock);

  if (report) {
    wifi_nl_rx_ready();
  }
}

static void prv_flush(void) {
  pthread_mutex_lock(&s_ev_lock);
  s_ev_head = 0;
  s_ev_count = 0;
  pthread_mutex_unlock(&s_ev_lock);

  pthread_mutex_lock(&s_rx_lock);
  s_rx_head = 0;
  s_rx_count = 0;
  pthread_mutex_unlock(&s_rx_lock);
}

struct prv_reply {
  int err;
  bool done;
  int (*handler)(struct nl_msg *msg, void *arg);
  void *arg;
};

static int prv_err_cb(struct sockaddr_nl *nla, struct nlmsgerr *err, void *arg) {
  struct prv_reply *r = arg;

  r->err = err->error;
  r->done = true;
  return NL_STOP;
}

static int prv_finish_cb(struct nl_msg *msg, void *arg) {
  struct prv_reply *r = arg;

  r->done = true;
  return NL_SKIP;
}

static int prv_valid_cb(struct nl_msg *msg, void *arg) {
  struct prv_reply *r = arg;

  return r->handler != NULL ? r->handler(msg, r->arg) : NL_OK;
}

static struct nl_msg *prv_msg(uint8_t cmd, int flags) {
  struct nl_msg *msg = nlmsg_alloc();

  if (msg == NULL) {
    return NULL;
  }

  genlmsg_put(msg, NL_AUTO_PORT, NL_AUTO_SEQ, s_family, 0, flags, cmd, 0);
  nla_put_u32(msg, NL80211_ATTR_IFINDEX, (uint32_t)s_ifindex);

  return msg;
}

static int prv_exec(struct nl_msg *msg, int (*handler)(struct nl_msg *msg, void *arg), void *arg) {
  struct prv_reply r = {.handler = handler, .arg = arg};
  struct nl_cb *cb;
  int ret;

  if (msg == NULL) {
    return -ENOMEM;
  }

  cb = nl_cb_alloc(NL_CB_DEFAULT);
  if (cb == NULL) {
    nlmsg_free(msg);
    return -ENOMEM;
  }

  nl_cb_err(cb, NL_CB_CUSTOM, prv_err_cb, &r);
  nl_cb_set(cb, NL_CB_FINISH, NL_CB_CUSTOM, prv_finish_cb, &r);
  nl_cb_set(cb, NL_CB_ACK, NL_CB_CUSTOM, prv_finish_cb, &r);
  nl_cb_set(cb, NL_CB_VALID, NL_CB_CUSTOM, prv_valid_cb, &r);

  pthread_mutex_lock(&s_cmd_lock);
  ret = nl_send_auto(s_cmd, msg);
  if (ret >= 0) {
    while (!r.done) {
      ret = nl_recvmsgs(s_cmd, cb);
      if (ret < 0 && !r.done) {
        r.err = -EIO;
        break;
      }
    }
  } else {
    r.err = -EIO;
  }
  pthread_mutex_unlock(&s_cmd_lock);

  nl_cb_put(cb);
  nlmsg_free(msg);

  return r.err;
}

static int prv_ifflags(bool up) {
  struct ifreq ifr = {0};
  int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  int ret = 0;

  if (fd < 0) {
    return -errno;
  }

  strncpy(ifr.ifr_name, s_ifname, IFNAMSIZ - 1);
  if (ioctl(fd, SIOCGIFFLAGS, &ifr) != 0) {
    ret = -errno;
  } else {
    ifr.ifr_flags = (short)(up ? (ifr.ifr_flags | IFF_UP) : (ifr.ifr_flags & ~IFF_UP));
    if (ioctl(fd, SIOCSIFFLAGS, &ifr) != 0) {
      ret = -errno;
    }
  }

  close(fd);
  return ret;
}

static int prv_hwaddr(const uint8_t *set, uint8_t *get) {
  struct ifreq ifr = {0};
  int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  int ret = 0;

  if (fd < 0) {
    return -errno;
  }

  strncpy(ifr.ifr_name, s_ifname, IFNAMSIZ - 1);
  if (set != NULL) {
    ifr.ifr_hwaddr.sa_family = ARPHRD_ETHER;
    memcpy(ifr.ifr_hwaddr.sa_data, set, WIFI_NL_ADDR_LEN);
    if (ioctl(fd, SIOCSIFHWADDR, &ifr) != 0) {
      ret = -errno;
    }
  } else if (ioctl(fd, SIOCGIFHWADDR, &ifr) != 0) {
    ret = -errno;
  } else {
    memcpy(get, ifr.ifr_hwaddr.sa_data, WIFI_NL_ADDR_LEN);
  }

  close(fd);
  return ret;
}

static int prv_wiphy_cb(struct nl_msg *msg, void *arg) {
  struct genlmsghdr *gnlh = nlmsg_data(nlmsg_hdr(msg));
  struct nlattr *tb[NL80211_ATTR_MAX + 1];
  struct nlattr *band[NL80211_BAND_ATTR_MAX + 1];
  struct nlattr *freq[NL80211_FREQUENCY_ATTR_MAX + 1];
  struct nlattr *b;
  struct nlattr *f;
  int rb;
  int rf;

  nla_parse(tb, NL80211_ATTR_MAX, genlmsg_attrdata(gnlh, 0), genlmsg_attrlen(gnlh, 0), NULL);
  if (tb[NL80211_ATTR_WIPHY_BANDS] == NULL) {
    return NL_SKIP;
  }

  nla_for_each_nested(b, tb[NL80211_ATTR_WIPHY_BANDS], rb) {
    nla_parse(band, NL80211_BAND_ATTR_MAX, nla_data(b), nla_len(b), NULL);
    if (band[NL80211_BAND_ATTR_FREQS] == NULL) {
      continue;
    }
    nla_for_each_nested(f, band[NL80211_BAND_ATTR_FREQS], rf) {
      nla_parse(freq, NL80211_FREQUENCY_ATTR_MAX, nla_data(f), nla_len(f), NULL);
      if (freq[NL80211_FREQUENCY_ATTR_FREQ] != NULL &&
          freq[NL80211_FREQUENCY_ATTR_DISABLED] == NULL && s_num_freqs < FREQS_MAX) {
        s_freqs[s_num_freqs++] = (uint16_t)nla_get_u32(freq[NL80211_FREQUENCY_ATTR_FREQ]);
      }
    }
  }

  return NL_SKIP;
}

static bool prv_has_freq(uint16_t freq) {
  for (size_t i = 0U; i < s_num_freqs; i++) {
    if (s_freqs[i] == freq) {
      return true;
    }
  }

  return false;
}

static int prv_bss_cb(struct nl_msg *msg, void *arg) {
  struct genlmsghdr *gnlh = nlmsg_data(nlmsg_hdr(msg));
  struct nlattr *tb[NL80211_ATTR_MAX + 1];
  struct nlattr *bss[NL80211_BSS_MAX + 1];
  struct wifi_nl_event ev = {.type = WIFI_NL_EV_BSS};
  struct nlattr *ies;

  nla_parse(tb, NL80211_ATTR_MAX, genlmsg_attrdata(gnlh, 0), genlmsg_attrlen(gnlh, 0), NULL);
  if (tb[NL80211_ATTR_BSS] == NULL ||
      nla_parse_nested(bss, NL80211_BSS_MAX, tb[NL80211_ATTR_BSS], NULL) != 0 ||
      bss[NL80211_BSS_BSSID] == NULL || bss[NL80211_BSS_FREQUENCY] == NULL) {
    return NL_SKIP;
  }

  memcpy(ev.addr, nla_data(bss[NL80211_BSS_BSSID]), WIFI_NL_ADDR_LEN);
  ev.freq = (uint16_t)nla_get_u32(bss[NL80211_BSS_FREQUENCY]);
  if (bss[NL80211_BSS_SIGNAL_MBM] != NULL) {
    ev.signal = (int8_t)((int32_t)nla_get_u32(bss[NL80211_BSS_SIGNAL_MBM]) / 100);
  }
  if (bss[NL80211_BSS_CAPABILITY] != NULL) {
    ev.capability = nla_get_u16(bss[NL80211_BSS_CAPABILITY]);
  }

  ies = bss[NL80211_BSS_INFORMATION_ELEMENTS];
  if (ies == NULL) {
    ies = bss[NL80211_BSS_BEACON_IES];
  }
  if (ies != NULL && (size_t)nla_len(ies) <= sizeof(ev.data)) {
    ev.len = (size_t)nla_len(ies);
    memcpy(ev.data, nla_data(ies), ev.len);
  }

  prv_queue_event(&ev);
  return NL_SKIP;
}

static void prv_scan_results(void) {
  struct wifi_nl_event done = {.type = WIFI_NL_EV_SCAN_DONE};

  done.status = prv_exec(prv_msg(NL80211_CMD_GET_SCAN, NLM_F_DUMP), prv_bss_cb, NULL);
  prv_queue_event(&done);
}

static void prv_frame_event(enum wifi_nl_event_type type, struct nlattr **tb) {
  struct wifi_nl_event ev = {.type = type};

  if (tb[NL80211_ATTR_TIMED_OUT] != NULL) {
    ev.type = WIFI_NL_EV_TIMEOUT;
  } else if (tb[NL80211_ATTR_FRAME] != NULL &&
             (size_t)nla_len(tb[NL80211_ATTR_FRAME]) <= sizeof(ev.data)) {
    ev.len = (size_t)nla_len(tb[NL80211_ATTR_FRAME]);
    memcpy(ev.data, nla_data(tb[NL80211_ATTR_FRAME]), ev.len);
  } else {
    return;
  }

  if (tb[NL80211_ATTR_MAC] != NULL) {
    memcpy(ev.addr, nla_data(tb[NL80211_ATTR_MAC]), WIFI_NL_ADDR_LEN);
  }
  if (tb[NL80211_ATTR_WIPHY_FREQ] != NULL) {
    ev.freq = (uint16_t)nla_get_u32(tb[NL80211_ATTR_WIPHY_FREQ]);
  }

  prv_queue_event(&ev);
}

static void prv_cqm_event(struct nlattr **tb) {
  struct nlattr *cqm[NL80211_ATTR_CQM_MAX + 1];
  struct wifi_nl_event ev = {.type = WIFI_NL_EV_SIGNAL};

  if (tb[NL80211_ATTR_CQM] == NULL ||
      nla_parse_nested(cqm, NL80211_ATTR_CQM_MAX, tb[NL80211_ATTR_CQM], NULL) != 0 ||
      cqm[NL80211_ATTR_CQM_RSSI_THRESHOLD_EVENT] == NULL) {
    return;
  }

  ev.status = nla_get_u32(cqm[NL80211_ATTR_CQM_RSSI_THRESHOLD_EVENT]) ==
              NL80211_CQM_RSSI_THRESHOLD_EVENT_LOW;
  if (cqm[NL80211_ATTR_CQM_RSSI_LEVEL] != NULL) {
    ev.signal = (int8_t)(int32_t)nla_get_u32(cqm[NL80211_ATTR_CQM_RSSI_LEVEL]);
  }

  prv_queue_event(&ev);
}

static int prv_event_cb(struct nl_msg *msg, void *arg) {
  struct genlmsghdr *gnlh = nlmsg_data(nlmsg_hdr(msg));
  struct nlattr *tb[NL80211_ATTR_MAX + 1];

  nla_parse(tb, NL80211_ATTR_MAX, genlmsg_attrdata(gnlh, 0), genlmsg_attrlen(gnlh, 0), NULL);
  if (tb[NL80211_ATTR_IFINDEX] == NULL || (int)nla_get_u32(tb[NL80211_ATTR_IFINDEX]) != s_ifindex) {
    return NL_SKIP;
  }

  switch (gnlh->cmd) {
    case NL80211_CMD_NEW_SCAN_RESULTS:
      prv_scan_results();
      break;
    case NL80211_CMD_SCAN_ABORTED:
      prv_queue_event(&(struct wifi_nl_event){.type = WIFI_NL_EV_SCAN_DONE, .status = -ECANCELED});
      break;
    case NL80211_CMD_AUTHENTICATE:
      prv_frame_event(WIFI_NL_EV_AUTH, tb);
      break;
    case NL80211_CMD_ASSOCIATE:
      prv_frame_event(WIFI_NL_EV_ASSOC, tb);
      break;
    case NL80211_CMD_DEAUTHENTICATE:
    case NL80211_CMD_DISASSOCIATE:
      prv_frame_event(WIFI_NL_EV_DEAUTH, tb);
      break;
    case NL80211_CMD_FRAME:
      prv_frame_event(WIFI_NL_EV_FRAME, tb);
      break;
    case NL80211_CMD_FRAME_TX_STATUS: {
      struct wifi_nl_event ev = {
        .type = WIFI_NL_EV_TX_STATUS,
        .status = tb[NL80211_ATTR_ACK] != NULL,
      };

      if (tb[NL80211_ATTR_FRAME] != NULL &&
          (size_t)nla_len(tb[NL80211_ATTR_FRAME]) <= sizeof(ev.data)) {
        ev.len = (size_t)nla_len(tb[NL80211_ATTR_FRAME]);
        memcpy(ev.data, nla_data(tb[NL80211_ATTR_FRAME]), ev.len);
        prv_queue_event(&ev);
      }
      break;
    }
    case NL80211_CMD_NOTIFY_CQM:
      prv_cqm_event(tb);
      break;
    default:
      break;
  }

  return NL_SKIP;
}

static void *prv_event_thread(void *arg) {
  struct pollfd fds[] = {
    {.fd = nl_socket_get_fd(s_events_sock), .events = POLLIN},
    {.fd = nl_socket_get_fd(s_mgmt), .events = POLLIN},
  };

  for (;;) {
    if (poll(fds, 2, -1) < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    if ((fds[0].revents & POLLIN) != 0) {
      nl_recvmsgs_default(s_events_sock);
    }
    if ((fds[1].revents & POLLIN) != 0) {
      nl_recvmsgs_default(s_mgmt);
    }
  }

  fprintf(stderr, "%s: %s\n", s_ifname, strerror(errno));
  return NULL;
}

static void *prv_rx_thread(void *arg) {
  uint8_t buf[ETH_FRAME_MAX + 1];

  for (;;) {
    struct sockaddr_ll from;
    socklen_t from_len = sizeof(from);
    ssize_t n = recvfrom(s_pkt_fd, buf, sizeof(buf), 0, (struct sockaddr *)&from, &from_len);

    // The interface going down is told once
    if (n < 0) {
      if (errno == EINTR || errno == ENETDOWN) {
        continue;
      }
      break;
    }
    if (from.sll_pkttype == PACKET_OUTGOING || n < ETH_FRAME_MIN || n > ETH_FRAME_MAX) {
      continue;
    }

    prv_queue_frame(buf, (size_t)n);
  }

  fprintf(stderr, "%s: %s\n", s_ifname, strerror(errno));
  return NULL;
}

static struct nl_sock *prv_socket(void) {
  struct nl_sock *sk = nl_socket_alloc();

  if (sk == NULL || genl_connect(sk) != 0) {
    fprintf(stderr, "%s: cannot open nl80211\n", s_ifname);
    exit(1);
  }

  return sk;
}

static void prv_join_group(const char *name) {
  int grp = genl_ctrl_resolve_grp(s_cmd, "nl80211", name);

  if (grp < 0 || nl_socket_add_membership(s_events_sock, grp) != 0) {
    fprintf(stderr, "%s: cannot join nl80211 %s events\n", s_ifname, name);
    exit(1);
  }
}

static void prv_init(void) {
  struct sockaddr_ll sll = {.sll_family = AF_PACKET, .sll_protocol = htons(ETH_P_ALL)};
  struct nl_msg *msg;
  pthread_t tid;

  if (s_ifname == NULL) {
    return;
  }

  s_ifindex = (int)if_nametoindex(s_ifname);
  if (s_ifindex == 0) {
    fprintf(stderr, "%s: no such interface\n", s_ifname);
    exit(1);
  }

  s_cmd = prv_socket();
  s_events_sock = prv_socket();
  s_mgmt = prv_socket();
  s_family = genl_ctrl_resolve(s_cmd, "nl80211");
  if (s_family < 0) {
    fprintf(stderr, "%s: no nl80211\n", s_ifname);
    exit(1);
  }

  prv_join_group("scan");
  prv_join_group("mlme");
  nl_socket_disable_seq_check(s_events_sock);
  nl_socket_disable_seq_check(s_mgmt);
  nl_socket_modify_cb(s_events_sock, NL_CB_VALID, NL_CB_CUSTOM, prv_event_cb, NULL);
  nl_socket_modify_cb(s_mgmt, NL_CB_VALID, NL_CB_CUSTOM, prv_event_cb, NULL);

  msg = prv_msg(NL80211_CMD_GET_WIPHY, NLM_F_DUMP);
  if (msg != NULL) {
    nla_put_flag(msg, NL80211_ATTR_SPLIT_WIPHY_DUMP);
  }
  if (prv_exec(msg, prv_wiphy_cb, NULL) != 0 || s_num_freqs == 0U) {
    fprintf(stderr, "%s: no channels\n", s_ifname);
    exit(1);
  }

  s_pkt_fd = socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, htons(ETH_P_ALL));
  sll.sll_ifindex = s_ifindex;
  if (s_pkt_fd < 0 || bind(s_pkt_fd, (struct sockaddr *)&sll, sizeof(sll)) != 0) {
    fprintf(stderr, "%s: cannot open packet socket: %s\n", s_ifname, strerror(errno));
    exit(1);
  }

  (void)prv_ifflags(false);

  pthread_create(&tid, NULL, prv_event_thread, NULL);
  pthread_detach(tid);
  pthread_create(&tid, NULL, prv_rx_thread, NULL);
  pthread_detach(tid);
}

bool wifi_nl_bottom_attached(void) {
  return s_pkt_fd >= 0;
}

// Sent from the socket the kernel then tells of, acknowledged on its thread
static int prv_send_mgmt_sock(struct nl_msg *msg) {
  int ret;

  if (msg == NULL) {
    return -ENOMEM;
  }

  ret = nl_send_auto(s_mgmt, msg);
  nlmsg_free(msg);

  return ret < 0 ? -EIO : 0;
}

static int prv_register_frame(uint16_t type) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_REGISTER_FRAME, 0);

  if (msg != NULL) {
    nla_put_u16(msg, NL80211_ATTR_FRAME_TYPE, type);
    nla_put(msg, NL80211_ATTR_FRAME_MATCH, 0, NULL);
  }

  return prv_send_mgmt_sock(msg);
}

// The interface is taken down to change its type, which drops the frames registered for
static int prv_set_type(enum nl80211_iftype type, const uint8_t *addr) {
  // Authentication, association and reassociation requests, probe requests, disassociation,
  // deauthentication, action
  static const uint16_t ap_frames[] = {0x00b0, 0x0000, 0x0020, 0x0040, 0x00a0, 0x00c0, 0x00d0};
  struct nl_msg *msg;
  int ret;

  (void)prv_ifflags(false);

  msg = prv_msg(NL80211_CMD_SET_INTERFACE, 0);
  if (msg != NULL) {
    nla_put_u32(msg, NL80211_ATTR_IFTYPE, type);
  }
  ret = prv_exec(msg, NULL, NULL);
  if (ret != 0) {
    return ret;
  }

  if (addr != NULL) {
    ret = prv_hwaddr(addr, NULL);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_ifflags(true);
  if (ret != 0) {
    return ret;
  }

  if (type != NL80211_IFTYPE_AP) {
    return prv_register_frame(FRAME_TYPE_ACTION);
  }

  for (size_t i = 0U; ret == 0 && i < sizeof(ap_frames) / sizeof(ap_frames[0]); i++) {
    ret = prv_register_frame(ap_frames[i]);
  }

  return ret;
}

int wifi_nl_bottom_start(const uint8_t *addr, uint8_t addr_out[WIFI_NL_ADDR_LEN]) {
  int ret;

  if (!wifi_nl_bottom_attached()) {
    return -ENODEV;
  }

  prv_flush();
  s_ap = false;

  ret = prv_set_type(NL80211_IFTYPE_STATION, addr);
  if (ret != 0) {
    return ret;
  }

  ret = prv_hwaddr(NULL, addr_out);
  if (ret != 0) {
    return ret;
  }

  pthread_mutex_lock(&s_rx_lock);
  s_up = true;
  pthread_mutex_unlock(&s_rx_lock);

  return 0;
}

int wifi_nl_bottom_start_ap(const uint8_t *ssid, size_t ssid_len, bool hidden, uint16_t freq,
                            uint16_t beacon_int, uint8_t dtim, const uint8_t *head, size_t head_len,
                            const uint8_t *tail, size_t tail_len, uint32_t pairwise,
                            uint32_t group) {
  struct nl_msg *msg;
  int ret;

  if (!s_ap) {
    ret = prv_set_type(NL80211_IFTYPE_AP, NULL);
    if (ret != 0) {
      return ret;
    }
  }

  msg = prv_msg(s_ap ? NL80211_CMD_SET_BEACON : NL80211_CMD_START_AP, 0);
  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_BEACON_HEAD, (int)head_len, head);
  nla_put(msg, NL80211_ATTR_BEACON_TAIL, (int)tail_len, tail);
  if (!s_ap) {
    nla_put_u32(msg, NL80211_ATTR_BEACON_INTERVAL, beacon_int);
    nla_put_u32(msg, NL80211_ATTR_DTIM_PERIOD, dtim);
    nla_put(msg, NL80211_ATTR_SSID, (int)ssid_len, ssid);
    nla_put_u32(msg, NL80211_ATTR_HIDDEN_SSID,
                hidden ? NL80211_HIDDEN_SSID_ZERO_LEN : NL80211_HIDDEN_SSID_NOT_IN_USE);
    nla_put_u32(msg, NL80211_ATTR_WIPHY_FREQ, freq);
    nla_put_u32(msg, NL80211_ATTR_CHANNEL_WIDTH, NL80211_CHAN_WIDTH_20_NOHT);
    nla_put_u32(msg, NL80211_ATTR_CENTER_FREQ1, freq);
    nla_put_u32(msg, NL80211_ATTR_AUTH_TYPE, NL80211_AUTHTYPE_AUTOMATIC);
    if (pairwise != 0U) {
      nla_put_flag(msg, NL80211_ATTR_PRIVACY);
      nla_put_u32(msg, NL80211_ATTR_WPA_VERSIONS, NL80211_WPA_VERSION_2);
      nla_put_u32(msg, NL80211_ATTR_CIPHER_SUITES_PAIRWISE, pairwise);
      nla_put_u32(msg, NL80211_ATTR_CIPHER_SUITE_GROUP, group);
    }
  }

  ret = prv_exec(msg, NULL, NULL);
  if (ret == 0) {
    s_ap = true;
  } else if (!s_ap) {
    (void)prv_set_type(NL80211_IFTYPE_STATION, NULL);
  }

  return ret;
}

int wifi_nl_bottom_stop_ap(void) {
  int ret;

  if (!s_ap) {
    return 0;
  }

  ret = prv_exec(prv_msg(NL80211_CMD_STOP_AP, 0), NULL, NULL);
  s_ap = false;
  if (ret != 0) {
    return ret;
  }

  return prv_set_type(NL80211_IFTYPE_STATION, NULL);
}

int wifi_nl_bottom_new_station(const uint8_t mac[WIFI_NL_ADDR_LEN], uint16_t aid,
                               uint16_t capability, uint16_t listen_interval, const uint8_t *rates,
                               size_t num_rates, const uint8_t *ht_caps, bool mfp) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_NEW_STATION, 0);
  struct nl80211_sta_flag_update upd = {
    .mask = (1U << NL80211_STA_FLAG_AUTHENTICATED) | (1U << NL80211_STA_FLAG_ASSOCIATED) |
            (1U << NL80211_STA_FLAG_MFP) | (1U << NL80211_STA_FLAG_AUTHORIZED),
    .set = (1U << NL80211_STA_FLAG_AUTHENTICATED) | (1U << NL80211_STA_FLAG_ASSOCIATED) |
           (mfp ? (1U << NL80211_STA_FLAG_MFP) : 0U),
  };

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, mac);
  nla_put_u16(msg, NL80211_ATTR_STA_AID, aid);
  nla_put_u16(msg, NL80211_ATTR_STA_CAPABILITY, capability);
  nla_put_u16(msg, NL80211_ATTR_STA_LISTEN_INTERVAL, listen_interval);
  nla_put(msg, NL80211_ATTR_STA_SUPPORTED_RATES, (int)num_rates, rates);
  if (ht_caps != NULL) {
    nla_put(msg, NL80211_ATTR_HT_CAPABILITY, HT_CAPS_LEN, ht_caps);
  }
  nla_put(msg, NL80211_ATTR_STA_FLAGS2, sizeof(upd), &upd);

  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_del_station(const uint8_t mac[WIFI_NL_ADDR_LEN]) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_DEL_STATION, 0);

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, mac);

  return prv_exec(msg, NULL, NULL);
}

void wifi_nl_bottom_stop(void) {
  if (!wifi_nl_bottom_attached()) {
    return;
  }

  pthread_mutex_lock(&s_rx_lock);
  s_up = false;
  pthread_mutex_unlock(&s_rx_lock);

  if (s_ap) {
    (void)prv_exec(prv_msg(NL80211_CMD_STOP_AP, 0), NULL, NULL);
    s_ap = false;
  }
  (void)prv_ifflags(false);
  prv_flush();
}

int wifi_nl_bottom_scan(const uint8_t *ssid, size_t ssid_len, const uint16_t *freqs,
                        size_t num_freqs, bool passive) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_TRIGGER_SCAN, 0);
  struct nlattr *nest;

  if (msg == NULL) {
    return -ENOMEM;
  }

  if (!passive) {
    nest = nla_nest_start(msg, NL80211_ATTR_SCAN_SSIDS);
    nla_put(msg, 1, (int)ssid_len, ssid);
    nla_nest_end(msg, nest);
  }

  if (num_freqs > 0U) {
    nest = nla_nest_start(msg, NL80211_ATTR_SCAN_FREQUENCIES);
    for (size_t i = 0U; i < num_freqs; i++) {
      // The kernel refuses a channel the radio lacks, a controller leaves it out
      if (prv_has_freq(freqs[i])) {
        nla_put_u32(msg, (int)i + 1, freqs[i]);
      }
    }
    nla_nest_end(msg, nest);
  }

  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_auth(const uint8_t bssid[WIFI_NL_ADDR_LEN], uint16_t freq, const uint8_t *ssid,
                        size_t ssid_len, bool sae, const uint8_t *sae_data, size_t sae_len) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_AUTHENTICATE, 0);

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, bssid);
  nla_put_u32(msg, NL80211_ATTR_WIPHY_FREQ, freq);
  nla_put(msg, NL80211_ATTR_SSID, (int)ssid_len, ssid);
  nla_put_u32(msg, NL80211_ATTR_AUTH_TYPE,
              sae ? NL80211_AUTHTYPE_SAE : NL80211_AUTHTYPE_OPEN_SYSTEM);
  if (sae) {
    nla_put(msg, NL80211_ATTR_AUTH_DATA, (int)sae_len, sae_data);
  }

  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_assoc(const uint8_t bssid[WIFI_NL_ADDR_LEN], const uint8_t *prev_bssid,
                         uint16_t freq, const uint8_t *ssid, size_t ssid_len, const uint8_t *ies,
                         size_t ies_len, uint32_t pairwise, uint32_t group, bool mfp) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_ASSOCIATE, 0);

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, bssid);
  nla_put_u32(msg, NL80211_ATTR_WIPHY_FREQ, freq);
  nla_put(msg, NL80211_ATTR_SSID, (int)ssid_len, ssid);
  if (prev_bssid != NULL) {
    nla_put(msg, NL80211_ATTR_PREV_BSSID, WIFI_NL_ADDR_LEN, prev_bssid);
  }
  if (ies_len > 0U) {
    nla_put(msg, NL80211_ATTR_IE, (int)ies_len, ies);
  }
  // Closed until the key handshake, which an open network has none of
  if (pairwise != 0U) {
    nla_put_u32(msg, NL80211_ATTR_CIPHER_SUITES_PAIRWISE, pairwise);
    nla_put_flag(msg, NL80211_ATTR_CONTROL_PORT);
  }
  if (group != 0U) {
    nla_put_u32(msg, NL80211_ATTR_CIPHER_SUITE_GROUP, group);
  }
  if (mfp) {
    nla_put_u32(msg, NL80211_ATTR_USE_MFP, NL80211_MFP_REQUIRED);
  }
  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_deauth(const uint8_t bssid[WIFI_NL_ADDR_LEN], uint16_t reason) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_DEAUTHENTICATE, 0);

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, bssid);
  nla_put_u16(msg, NL80211_ATTR_REASON_CODE, reason);

  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_frame(const uint8_t *frame, size_t len) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_FRAME, 0);

  if (msg != NULL) {
    nla_put(msg, NL80211_ATTR_FRAME, (int)len, frame);
  }

  return prv_send_mgmt_sock(msg);
}

int wifi_nl_bottom_key(uint32_t cipher, uint8_t idx, const uint8_t *mac, const uint8_t *key,
                       size_t key_len, const uint8_t *seq, size_t seq_len, bool tx) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_NEW_KEY, 0);
  int ret;

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_KEY_DATA, (int)key_len, key);
  nla_put_u8(msg, NL80211_ATTR_KEY_IDX, idx);
  nla_put_u32(msg, NL80211_ATTR_KEY_CIPHER, cipher);
  if (seq != NULL && seq_len > 0U) {
    nla_put(msg, NL80211_ATTR_KEY_SEQ, (int)seq_len, seq);
  }
  if (mac != NULL) {
    nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, mac);
    nla_put_u32(msg, NL80211_ATTR_KEY_TYPE, NL80211_KEYTYPE_PAIRWISE);
  } else {
    nla_put_u32(msg, NL80211_ATTR_KEY_TYPE, NL80211_KEYTYPE_GROUP);
  }

  ret = prv_exec(msg, NULL, NULL);
  if (ret != 0 || !tx) {
    return ret;
  }

  msg = prv_msg(NL80211_CMD_SET_KEY, 0);
  if (msg == NULL) {
    return -ENOMEM;
  }
  nla_put_u8(msg, NL80211_ATTR_KEY_IDX, idx);
  if (idx >= 4U) {
    nla_put_flag(msg, NL80211_ATTR_KEY_DEFAULT_MGMT);
  } else {
    struct nlattr *types;

    // Only for group frames: unicast ones wait for the key of their station
    nla_put_flag(msg, NL80211_ATTR_KEY_DEFAULT);
    types = nla_nest_start(msg, NL80211_ATTR_KEY_DEFAULT_TYPES);
    nla_put_flag(msg, NL80211_KEY_DEFAULT_TYPE_MULTICAST);
    nla_nest_end(msg, types);
  }

  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_authorize(const uint8_t mac[WIFI_NL_ADDR_LEN], bool open) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_SET_STATION, 0);
  struct nl80211_sta_flag_update upd = {
    .mask = 1U << NL80211_STA_FLAG_AUTHORIZED,
    .set = open ? (1U << NL80211_STA_FLAG_AUTHORIZED) : 0U,
  };

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, mac);
  nla_put(msg, NL80211_ATTR_STA_FLAGS2, sizeof(upd), &upd);

  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_signal_threshold(int threshold, int hysteresis) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_SET_CQM, 0);
  struct nlattr *nest;
  int32_t thold = threshold;

  if (msg == NULL) {
    return -ENOMEM;
  }

  nest = nla_nest_start(msg, NL80211_ATTR_CQM);
  nla_put(msg, NL80211_ATTR_CQM_RSSI_THOLD, sizeof(thold), &thold);
  nla_put_u32(msg, NL80211_ATTR_CQM_RSSI_HYST, (uint32_t)hysteresis);
  nla_nest_end(msg, nest);

  return prv_exec(msg, NULL, NULL);
}

int wifi_nl_bottom_power_save(bool enable) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_SET_POWER_SAVE, 0);

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put_u32(msg, NL80211_ATTR_PS_STATE, enable ? NL80211_PS_ENABLED : NL80211_PS_DISABLED);

  return prv_exec(msg, NULL, NULL);
}

struct prv_station {
  int8_t signal;
  uint32_t rate_kbps;
  bool found;
};

static int prv_station_cb(struct nl_msg *msg, void *arg) {
  struct prv_station *st = arg;
  struct genlmsghdr *gnlh = nlmsg_data(nlmsg_hdr(msg));
  struct nlattr *tb[NL80211_ATTR_MAX + 1];
  struct nlattr *info[NL80211_STA_INFO_MAX + 1];
  struct nlattr *rate[NL80211_RATE_INFO_MAX + 1];

  nla_parse(tb, NL80211_ATTR_MAX, genlmsg_attrdata(gnlh, 0), genlmsg_attrlen(gnlh, 0), NULL);
  if (tb[NL80211_ATTR_STA_INFO] == NULL ||
      nla_parse_nested(info, NL80211_STA_INFO_MAX, tb[NL80211_ATTR_STA_INFO], NULL) != 0) {
    return NL_SKIP;
  }

  st->found = true;
  if (info[NL80211_STA_INFO_SIGNAL] != NULL) {
    st->signal = (int8_t)nla_get_u8(info[NL80211_STA_INFO_SIGNAL]);
  }
  if (info[NL80211_STA_INFO_TX_BITRATE] != NULL &&
      nla_parse_nested(rate, NL80211_RATE_INFO_MAX, info[NL80211_STA_INFO_TX_BITRATE], NULL) == 0) {
    if (rate[NL80211_RATE_INFO_BITRATE32] != NULL) {
      st->rate_kbps = nla_get_u32(rate[NL80211_RATE_INFO_BITRATE32]) * 100U;
    } else if (rate[NL80211_RATE_INFO_BITRATE] != NULL) {
      st->rate_kbps = nla_get_u16(rate[NL80211_RATE_INFO_BITRATE]) * 100U;
    }
  }

  return NL_SKIP;
}

int wifi_nl_bottom_station(const uint8_t mac[WIFI_NL_ADDR_LEN], int8_t *signal,
                           uint32_t *rate_kbps) {
  struct nl_msg *msg = prv_msg(NL80211_CMD_GET_STATION, 0);
  struct prv_station st = {0};
  int ret;

  if (msg == NULL) {
    return -ENOMEM;
  }

  nla_put(msg, NL80211_ATTR_MAC, WIFI_NL_ADDR_LEN, mac);
  ret = prv_exec(msg, prv_station_cb, &st);
  if (ret != 0) {
    return ret;
  }
  if (!st.found) {
    return -ENOTCONN;
  }

  *signal = st.signal;
  *rate_kbps = st.rate_kbps;
  return 0;
}

int wifi_nl_bottom_send(const void *buf, size_t len) {
  ssize_t n;

  do {
    n = send(s_pkt_fd, buf, len, 0);
  } while (n < 0 && errno == EINTR);

  return n == (ssize_t)len ? 0 : -1;
}

static void prv_set_ifname(const char *value) {
  s_ifname = value;
}

POSIX_HOST_OPTION(.flag = 'w', .arg = "ifname",
                  .help = "attach the Wi-Fi controller to this wireless interface (Linux)",
                  .set = prv_set_ifname)
POSIX_HOST_HOOK(.init = prv_init)
