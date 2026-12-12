/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <host/ble_br_gap.h>

/**
 * @defgroup bluetooth_link Classic link
 * @ingroup bluetooth
 * @brief The connections to peers over Bluetooth Classic, which the profiles share.
 *
 * The subsystem takes the connections of peers, goes back to the peer the device was last
 * connected to, at start, and to a peer whose link is lost, and puts an idle link in sniff mode.
 * Its clients, the profiles, follow the links as listeners and connect their services over them.
 *
 * There are as many links as the host takes (@c CONFIG_NIMBLE_BLE_BREDR_MAX_CONNECTIONS), each
 * to another peer. A link is told by the address of its peer, in the events and in the
 * functions.
 *
 * The events are given on the thread of the Bluetooth host. The functions may be called from
 * any thread, also from an event: they run on that thread and wait for it.
 *
 * The functions return 0 or a negative errno. A status or a reason in an event is 0 or a code
 * of the Bluetooth host, a positive @c BLE_HS_* of host/ble_hs.h, which also carries what the
 * controller or the peer said (@c BLE_HS_HCI_ERR).
 * @{
 */

/** @brief Length of an address, in bytes. */
#define PBL_BT_LINK_ADDR_LEN 6U

/** @brief What happened. */
enum pbl_bt_link_event_type {
  /** The peer to go back to is being connected to, after a start. */
  PBL_BT_LINK_EVENT_CONNECTING,
  /** A peer connected. */
  PBL_BT_LINK_EVENT_UP,
  /**
   * The clients are to connect their services, as the device asked for the link. A peer that
   * connects by itself connects them itself. Told again at each attempt to get back to a peer
   * whose link stayed.
   */
  PBL_BT_LINK_EVENT_SERVICES,
  /** The link is encrypted. */
  PBL_BT_LINK_EVENT_ENCRYPTED,
  /**
   * The peer failed to authenticate, or says it has no key for the device: the device stops going
   * back to it by itself. Nothing of the peer is removed, as whoever answers at its address can
   * say so: deleting the bond is for the application.
   */
  PBL_BT_LINK_EVENT_UNTRUSTED,
  /** Connecting to a peer failed: @c status. */
  PBL_BT_LINK_EVENT_FAILED,
  /** The peer disconnected: @c down. */
  PBL_BT_LINK_EVENT_DOWN,
  /** The link went to sniff mode, or back to active: @c mode. */
  PBL_BT_LINK_EVENT_MODE,
  /**
   * What peers can do changed, with @ref pbl_bt_link_set_discoverable or as its time ran out:
   * @c discoverable.
   */
  PBL_BT_LINK_EVENT_DISCOVERABLE,
};

/** @brief An event. */
struct pbl_bt_link_event {
  /** What happened, which tells the member that holds the rest. */
  enum pbl_bt_link_event_type type;
  /**
   * Address of the peer of the link, @ref PBL_BT_LINK_ADDR_LEN bytes, the least significant
   * first; @c nullptr with @ref PBL_BT_LINK_EVENT_DISCOVERABLE, which is about no link.
   */
  const uint8_t *addr;
  /** Connection to the peer; only valid while it is connected. */
  uint16_t conn_handle;
  union {
    /** Why it failed: a code of the host. */
    int status;
    struct {
      /** Why: a code of the host. */
      int reason;
    } down;
    struct {
      /** Whether the link is in sniff mode. */
      bool sniff;
      /** How often the two devices then meet, in ms. */
      uint32_t interval_ms;
    } mode;
    struct {
      /** Whether peers can find the device and pair with it over Bluetooth Classic. */
      bool on;
    } discoverable;
  };
};

/**
 * @brief Takes an event.
 *
 * @param event Event, valid during the call only.
 * @param arg Argument given with the function.
 */
typedef void pbl_bt_link_event_fn(const struct pbl_bt_link_event *event, void *arg);

/** @brief A taker of the events: a client, or the application. */
struct pbl_bt_link_listener {
  /** Called with every event, the listeners in the order they were registered. */
  pbl_bt_link_event_fn *fn;
  /** Argument for @c fn. */
  void *arg;
  /**
   * Whether getting back to a peer waits for the service of this client: it then tells with
   * @ref pbl_bt_link_client_ready and @ref pbl_bt_link_client_failed.
   */
  bool gates;
  /** @cond INTERNAL_HIDDEN */
  struct pbl_bt_link_listener *next;
  /** @endcond */
};

/** @brief State of a link. */
struct pbl_bt_link_status {
  /** Whether the peer is connected. */
  bool up;
  /** Whether the link is encrypted. */
  bool encrypted;
  /** Whether the link is in sniff mode. */
  bool sniff;
  /** Whether the device is trying to get back to the peer. */
  bool reconnecting;
  /** Connection to the peer, if it is connected. */
  uint16_t conn_handle;
  /** Address of the peer. */
  uint8_t addr[PBL_BT_LINK_ADDR_LEN];
};

/**
 * @brief Initialize the subsystem.
 *
 * Call it once the host is initialized, before it starts. It takes the events of the Classic
 * connections of the host.
 *
 * @param gap_event_fn Called with every one of those events once the subsystem has seen it, or
 *        @c nullptr. Pairing is left to it, as answering a request to confirm a passkey.
 * @param arg Argument for @p gap_event_fn.
 */
void pbl_bt_link_init(ble_br_gap_event_fn *gap_event_fn, void *arg);

/**
 * @brief Add a taker of the events. Call it before the host starts.
 *
 * @param listener Listener, which has to stay valid.
 */
void pbl_bt_link_listener_register(struct pbl_bt_link_listener *listener);

/**
 * @brief Start taking connections, and go back to a peer if one is known.
 *
 * Call it once the host is in sync with its controller, with the file system mounted. Peers that
 * know the device can connect from then on. The device tries a few times to connect to the peer
 * it was last connected to, or else to the first one it has a link key of.
 *
 * @return 0, @c -ENOTSUP if the controller has no Bluetooth Classic, @c -EIO if the host
 *         refuses.
 */
int pbl_bt_link_start(void);

/**
 * @brief Stop taking connections, and disconnect from every peer.
 *
 * No peer can connect, nor find the device, until @ref pbl_bt_link_start is called again. The
 * device does not listen meanwhile, which saves power.
 *
 * @return 0, or @c -EIO if the host refuses.
 */
int pbl_bt_link_stop(void);

/**
 * @brief Let peers find the device and pair with it over Bluetooth Classic, or not.
 *
 * Peers that already know the device connect either way. Neither is possible while the host has
 * as many links as it takes (@c CONFIG_NIMBLE_BLE_BREDR_MAX_CONNECTIONS): the device then stops
 * listening, which saves power, and listens again when a link ends.
 *
 * Turned on, it turns off by itself after @c CONFIG_BT_LINK_DISCOVERABLE_TIMEOUT_S seconds,
 * with a @ref PBL_BT_LINK_EVENT_DISCOVERABLE, unless that is 0; turning it on again starts
 * the time again.
 *
 * @param on Whether peers can find it.
 * @return 0, with a @ref PBL_BT_LINK_EVENT_DISCOVERABLE given before it returns, or @c -EIO if
 *         the host refuses.
 */
int pbl_bt_link_set_discoverable(bool on);

/**
 * @brief Connect to a peer, and have the clients connect their services.
 *
 * With the peer already connected, only the services are connected.
 *
 * @param addr Address of the peer, @ref PBL_BT_LINK_ADDR_LEN bytes, or @c nullptr for the one to
 *        go back to, or the one seen last.
 * @return 0 if it started, @c -ENOENT if no peer is known, @c -EBUSY if there are as many
 *         links to other peers as the host takes, @c -EIO if the host refuses.
 */
int pbl_bt_link_connect(const uint8_t *addr);

/**
 * @brief Disconnect from a peer, and stop trying to get back to it.
 *
 * @param addr Address of the peer, or @c nullptr for every peer.
 * @return 0 if it started, or if attempts to connect were stopped; @c -ENOTCONN if there was
 *         neither a link nor an attempt; @c -EIO if the host refuses.
 */
int pbl_bt_link_disconnect(const uint8_t *addr);

/**
 * @brief Tell that the service of a client that gates is connected.
 *
 * The device then stops trying to get back to the peer.
 *
 * @param addr Address of the peer of the link.
 */
void pbl_bt_link_client_ready(const uint8_t *addr);

/**
 * @brief Tell that the service of a client that gates could not be connected.
 *
 * While the device tries to get back to the peer that counts as an attempt, and the next one
 * follows.
 *
 * @param addr Address of the peer of the link.
 */
void pbl_bt_link_client_failed(const uint8_t *addr);

/**
 * @brief Keep a link out of sniff mode, or let it go there when idle.
 *
 * For what cannot wait for the two devices to meet, as the audio of a call or a transfer. A
 * link in sniff mode is made active. The calls count: a link stays active until each one that
 * kept it so was taken back, by as many clients as there are. A link that ends takes them all
 * back, and without a link to the peer nothing is counted.
 *
 * @param addr Address of the peer of the link.
 * @param busy Whether the caller needs the link active.
 */
void pbl_bt_link_set_busy(const uint8_t *addr, bool busy);

/**
 * @brief Get the state of a link.
 *
 * @param addr Address of the peer, or @c nullptr for the one to go back to, or the one seen
 *        last.
 * @param[out] status Where to write it.
 * @return 0, or @c -ENOENT if no such peer is known.
 */
int pbl_bt_link_get_status(const uint8_t *addr, struct pbl_bt_link_status *status);

/**
 * @brief Get the peers there is a link to, or an attempt to get back to.
 *
 * @param[out] addrs Where to write their addresses.
 * @param max How many fit.
 * @return How many were written.
 */
size_t pbl_bt_link_get_peers(uint8_t (*addrs)[PBL_BT_LINK_ADDR_LEN], size_t max);

/**
 * @brief Tell whether peers can find the device.
 *
 * @return Whether @ref pbl_bt_link_set_discoverable turned it on, and its time has not run out.
 */
bool pbl_bt_link_is_discoverable(void);

/** @} */
