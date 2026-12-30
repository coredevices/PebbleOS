/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/device.h>
#include <pbl/drivers/net/phy.h>
#include <pbl/kernel/mutex.h>
#include <pbl/util/bits.h>

/**
 * @defgroup drivers_ethernet Ethernet
 * @ingroup drivers
 * @brief Ethernet controller class.
 *
 * An Ethernet MAC with its PHY. Frames go in and out by copy: pbl_eth_send() gathers a frame into
 * the controller's own buffers and pbl_eth_recv() copies the next received one out, so the
 * controller's DMA memory never leaves the driver. Frames exclude the preamble and the FCS, which
 * the controller adds and checks: a frame starts with the destination address and is at most
 * @ref PBL_ETH_FRAME_MAX bytes. The controller pads short frames.
 *
 * A controller may offload work, as its capabilities say: inserting the checksums of frames sent
 * with @ref PBL_ETH_TX_CSUM, for instance.
 *
 * Received frames are checked by the driver before they are handed out: those with a receive
 * error, a bad FCS, a length out of range or spread over several buffers are dropped.
 *
 * The user sets the callbacks with pbl_eth_set_callbacks() before pbl_eth_start(). The controller
 * says frames are waiting, or room to send came back, from its interrupt: the user then calls
 * pbl_eth_recv() until it returns @c -EAGAIN, or retries pbl_eth_send(), from thread context. The
 * link coming up or going down is reported from thread context, once the controller matches the
 * speed and duplex of the PHY.
 *
 * The MAC address is the one the driver gives, or else is derived from the microcontroller's
 * unique ID, as a locally administered address that stays the same across boots.
 *
 * @code{.c}
 * pbl_eth_set_callbacks(eth, &s_callbacks, nullptr);
 * ret = pbl_eth_start(eth);
 * ...
 * while ((len = pbl_eth_recv(eth, frame, sizeof(frame))) >= 0) {
 *   handle(frame, len);
 * }
 * @endcode
 * @{
 */

/** Length of a MAC address. */
#define PBL_ETH_ADDR_LEN 6U

/** Length of the Ethernet header: destination, source and EtherType. */
#define PBL_ETH_HDR_LEN 14U

/** Largest payload of a frame. */
#define PBL_ETH_MTU 1500U

/** Largest frame, without the FCS. */
#define PBL_ETH_FRAME_MAX (PBL_ETH_HDR_LEN + PBL_ETH_MTU)

/** Receive every frame, whatever its destination. */
#define PBL_ETH_FILTER_PROMISC PBL_BIT(0)
/** Receive every multicast frame. */
#define PBL_ETH_FILTER_ALLMULTI PBL_BIT(1)

/**
 * The controller inserts the checksums of IPv4 and IPv6 packets without extension headers: the
 * IPv4 header checksum and the TCP, UDP, ICMP or ICMPv6 checksum, of frames sent with
 * @ref PBL_ETH_TX_CSUM.
 */
#define PBL_ETH_CAP_TX_CSUM PBL_BIT(0)

/**
 * Insert the checksums of the frame, an IPv4 or IPv6 packet as @ref PBL_ETH_CAP_TX_CSUM says,
 * whose checksum fields are zero.
 */
#define PBL_ETH_TX_CSUM PBL_BIT(0)

/** @brief A piece of a frame to send. */
struct pbl_eth_buf {
  /** Bytes. */
  const void *data;
  /** Number of bytes. */
  size_t len;
};

struct pbl_eth;

/** @brief What the user does with what a controller reports. */
struct pbl_eth_callbacks {
  /** Received frames are waiting. From the controller's interrupt. */
  void (*rx_ready)(const struct pbl_eth *eth, void *arg);
  /** Room to send came back. From the controller's interrupt. */
  void (*tx_ready)(const struct pbl_eth *eth, void *arg);
  /** The link came up or went down. From thread context. */
  void (*link_changed)(const struct pbl_eth *eth, bool up, void *arg);
};

/** @brief Ethernet driver operations, called with the device lock held. */
struct pbl_eth_ops {
  /** PBL_ETH_CAP_* offloads the controller does. */
  uint32_t caps;
  /** Set the controller up, stopped, with the MAC address @p addr. Returns 0 or a negative errno.
   */
  int (*init)(const struct pbl_eth *eth, const uint8_t addr[PBL_ETH_ADDR_LEN]);
  /** Start receiving and sending. Returns 0 or a negative errno. */
  int (*start)(const struct pbl_eth *eth);
  /** Stop receiving and sending, dropping the frames in flight. Returns 0 or a negative errno. */
  int (*stop)(const struct pbl_eth *eth);
  /** Match the speed and duplex of a link that came up. Returns 0 or a negative errno. */
  int (*adjust_link)(const struct pbl_eth *eth, const struct pbl_net_phy_link *link);
  /**
   * Queue the frame gathered from @p bufs, @p len bytes in all, between @ref PBL_ETH_HDR_LEN and
   * @ref PBL_ETH_FRAME_MAX, with PBL_ETH_TX_* @p flags the controller has the capabilities of.
   * Returns 0 or @c -ENOBUFS while there is no room.
   */
  int (*send)(const struct pbl_eth *eth, const struct pbl_eth_buf *bufs, size_t num_bufs,
              size_t len, uint32_t flags);
  /**
   * Copy the next good received frame into @p buf. Returns its length, @c -EAGAIN without one, or
   * @c -EMSGSIZE if it does not fit, dropping it.
   */
  int (*recv)(const struct pbl_eth *eth, void *buf, size_t len);
  /**
   * Receive frames to the MAC address, broadcast and the @p num_mcast multicast addresses, or
   * more as PBL_ETH_FILTER_* @p flags say; a controller may let other multicast frames through.
   * Returns 0 or a negative errno.
   */
  int (*set_filter)(const struct pbl_eth *eth, uint32_t flags,
                    const uint8_t (*mcast)[PBL_ETH_ADDR_LEN], size_t num_mcast);
};

/** @cond INTERNAL_HIDDEN */
struct pbl_eth_state {
  struct pbl_mutex lock;
  const struct pbl_eth_callbacks *cb;
  void *arg;
  struct pbl_net_phy_listener phy_listener;
  const struct pbl_eth *eth;
  uint8_t addr[PBL_ETH_ADDR_LEN];
  bool started;
  bool link_up;
};
/** @endcond */

/** @brief Ethernet controller. */
struct pbl_eth {
  /** Device. */
  struct pbl_device dev;
  /** Driver operations. */
  const struct pbl_eth_ops *ops;
  /** Runtime state. */
  struct pbl_eth_state *state;
  /** PHY. */
  const struct pbl_net_phy *phy;
  /** MAC address, or NULL to derive one. */
  const uint8_t *addr;
};

/** The board's Ethernet controller, from its @c ethernet role. */
extern const struct pbl_eth *const ETHERNET;

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_device_class pbl_eth_class;

int pbl_eth_dev_init(const struct pbl_device *dev);
/** @endcond */

/**
 * @brief Define the runtime state of an Ethernet controller.
 *
 * @param sym Symbol of the instance.
 */
#define PBL_ETH_STATE_DEFINE(sym) \
  PBL_DEVICE_STATE_DEFINE(sym);   \
  static struct pbl_eth_state sym##_eth_state

/**
 * @brief Initialize a struct pbl_eth.
 *
 * @param sym Symbol of the instance, as passed to PBL_ETH_STATE_DEFINE().
 * @param _name Device name.
 * @param _parent Parent device, or NULL.
 * @param _ops Driver operations.
 * @param _phy PHY.
 * @param _addr MAC address, an array of @ref PBL_ETH_ADDR_LEN bytes, or NULL to derive one.
 */
#define PBL_ETH_INIT(sym, _name, _parent, _ops, _phy, _addr)                             \
  {                                                                                      \
    .dev = PBL_DEVICE_INIT_CLASS(sym, _name, pbl_eth_dev_init, _parent, &pbl_eth_class), \
    .ops = (_ops),                                                                       \
    .state = &sym##_eth_state,                                                           \
    .phy = (_phy),                                                                       \
    .addr = (_addr),                                                                     \
  }

/**
 * @brief Set what is done with what the controller reports.
 *
 * @param eth Ethernet controller, stopped.
 * @param cb Callbacks, which stay in use.
 * @param arg Argument of the callbacks.
 */
void pbl_eth_set_callbacks(const struct pbl_eth *eth, const struct pbl_eth_callbacks *cb,
                           void *arg);

/**
 * @brief Start a controller and its PHY.
 *
 * @param eth Ethernet controller.
 * @return 0, @c -EALREADY if started, or another negative errno.
 */
int pbl_eth_start(const struct pbl_eth *eth);

/**
 * @brief Stop a controller and power its PHY down.
 *
 * A link that was up is reported down.
 *
 * @param eth Ethernet controller.
 * @return 0, @c -EALREADY if stopped, or another negative errno.
 */
int pbl_eth_stop(const struct pbl_eth *eth);

/**
 * @brief Send a frame.
 *
 * @param eth Ethernet controller.
 * @param bufs Pieces of the frame, which may be released on return.
 * @param num_bufs Number of pieces.
 * @param flags PBL_ETH_TX_* flags.
 * @return 0, @c -EMSGSIZE for a frame shorter than the header or longer than
 * @ref PBL_ETH_FRAME_MAX, @c -ENOTSUP for a flag the controller has no capability for,
 * @c -ENETDOWN while stopped or without link, @c -ENOBUFS while the controller has no room, or
 * another negative errno.
 */
int pbl_eth_send(const struct pbl_eth *eth, const struct pbl_eth_buf *bufs, size_t num_bufs,
                 uint32_t flags);

/**
 * @brief Get the offloads of a controller.
 *
 * @param eth Ethernet controller.
 * @return PBL_ETH_CAP_* flags.
 */
uint32_t pbl_eth_get_caps(const struct pbl_eth *eth);

/**
 * @brief Receive a frame.
 *
 * @param eth Ethernet controller.
 * @param buf Buffer, @ref PBL_ETH_FRAME_MAX bytes to take any frame.
 * @param len Size of @p buf.
 * @return Length of the frame, @c -EAGAIN without one, @c -EMSGSIZE if it did not fit and was
 * dropped, @c -ENETDOWN while stopped, or another negative errno.
 */
int pbl_eth_recv(const struct pbl_eth *eth, void *buf, size_t len);

/**
 * @brief Choose the frames to receive.
 *
 * @param eth Ethernet controller.
 * @param flags PBL_ETH_FILTER_* flags.
 * @param mcast Multicast addresses to receive.
 * @param num_mcast Number of multicast addresses.
 * @return 0, @c -EINVAL for an address that is not multicast, or another negative errno.
 */
int pbl_eth_set_filter(const struct pbl_eth *eth, uint32_t flags,
                       const uint8_t (*mcast)[PBL_ETH_ADDR_LEN], size_t num_mcast);

/**
 * @brief Get the MAC address.
 *
 * @param eth Ethernet controller.
 * @param[out] addr MAC address.
 */
void pbl_eth_get_addr(const struct pbl_eth *eth, uint8_t addr[PBL_ETH_ADDR_LEN]);

/**
 * @brief Check whether the link is up.
 *
 * @param eth Ethernet controller.
 * @return true while started with the link up.
 */
bool pbl_eth_link_is_up(const struct pbl_eth *eth);

/**
 * @brief Report received frames waiting. For drivers, from their interrupt.
 *
 * @param eth Ethernet controller.
 */
void pbl_eth_report_rx(const struct pbl_eth *eth);

/**
 * @brief Report room to send coming back. For drivers, from their interrupt.
 *
 * @param eth Ethernet controller.
 */
void pbl_eth_report_tx(const struct pbl_eth *eth);

/** @} */
