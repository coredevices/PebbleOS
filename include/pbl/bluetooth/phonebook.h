/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup bluetooth_phonebook Phone book
 * @ingroup bluetooth
 * @brief A copy of the phone book of a peer, to find who has a number.
 *
 * The phone book of a peer connected over Bluetooth Classic is read with the Phone Book Access
 * Profile, and the name that goes with each of its numbers is kept in a file. A name is then
 * found at once, also while the peer is busy or away. The copy is renewed when the peer says it
 * has another number of entries, or when there is none of that peer. The copies of two peers
 * are kept, each told by the address of its peer; the one a sync replaces is used until the
 * sync is done. A change of the contacts that keeps their number is only seen by
 * @ref pbl_bt_phonebook_sync.
 *
 * The subsystem is a client of the Classic link: it connects to the phone book of a peer as soon
 * as the link to it is encrypted, which the peer may ask its user to allow, and asks again a few
 * times if it is refused. It serves one peer at a time: the first whose link is encrypted, and
 * once that link ends another one that is there. It keeps the link out of sniff mode while the
 * peer is asked something. The copy of a peer stays until it is removed with
 * @ref pbl_bt_phonebook_clear, which an application that deletes the bond with a peer does.
 *
 * The events are given on the thread of the Bluetooth host. The functions may be called from any
 * thread.
 *
 * The functions return 0 or a negative errno. A status in an event is 0, a code of the
 * Bluetooth host if the host or the peer failed, a positive @c BLE_HS_* of host/ble_hs.h, or a
 * negative errno if the device did, as when the copy could not be written.
 * @{
 */

/** @brief Longest name, in bytes of UTF-8, without its terminator. */
#define PBL_BT_PHONEBOOK_NAME_MAX 40U
/** @brief Length of an address, in bytes. */
#define PBL_BT_PHONEBOOK_ADDR_LEN 6U

/** @brief What happened. */
enum pbl_bt_phonebook_event_type {
  /** The phone book of the peer connected, or failed to: @c connected. */
  PBL_BT_PHONEBOOK_EVENT_CONNECTED,
  /** The phone book of the peer disconnected. */
  PBL_BT_PHONEBOOK_EVENT_DISCONNECTED,
  /** The copy is that of the peer as it is: @c up_to_date. */
  PBL_BT_PHONEBOOK_EVENT_UP_TO_DATE,
  /**
   * A sync ended: @c sync. It comes once the copy is written, so after
   * @ref PBL_BT_PHONEBOOK_EVENT_DISCONNECTED for a sync the end of the connection cut short.
   */
  PBL_BT_PHONEBOOK_EVENT_SYNC_DONE,
  /** The answer to a lookup that had to ask the peer: @c lookup. */
  PBL_BT_PHONEBOOK_EVENT_LOOKUP,
  /** The answer to @ref pbl_bt_phonebook_entries : @c entries. */
  PBL_BT_PHONEBOOK_EVENT_ENTRIES,
};

/** @brief Where a name came from. */
enum pbl_bt_phonebook_origin {
  /** The copy. */
  PBL_BT_PHONEBOOK_ORIGIN_LOCAL,
  /** The peer, asked for it. */
  PBL_BT_PHONEBOOK_ORIGIN_REMOTE,
};

/** @brief An event. */
struct pbl_bt_phonebook_event {
  /** What happened, which tells the member that holds the rest. */
  enum pbl_bt_phonebook_event_type type;
  union {
    struct {
      /** 0 if it connected. */
      int status;
      /** Whether it goes over L2CAP, which is faster, instead of RFCOMM. */
      bool l2cap;
    } connected;
    struct {
      /** Numbers the copy has. */
      unsigned int numbers;
    } up_to_date;
    struct {
      /**
       * 0 if the whole phone book came and was kept. Otherwise what came is dropped, and the
       * copy there was, if any, stays.
       */
      int status;
      /** Entries with a name and a number that were kept; 0 if the sync failed. */
      unsigned int contacts;
      /** Numbers the copy has: a number that several entries have counts for each. */
      unsigned int numbers;
      /** Numbers that did not fit; 0 if the sync failed. */
      unsigned int left_out;
      /** How long the download took, in ms. */
      uint32_t duration_ms;
    } sync;
    struct {
      /** 0 if the question was answered. */
      int status;
      /** Address of the peer whose contact was asked for, or @c nullptr if it was any. */
      const uint8_t *addr;
      /** The number asked about. */
      const char *number;
      /**
       * The name that goes with it, or @c nullptr if there is none. One the peer gave is its
       * given name and its family name, cut to @ref PBL_BT_PHONEBOOK_NAME_MAX bytes.
       */
      const char *name;
      /** Where the name came from. */
      enum pbl_bt_phonebook_origin origin;
    } lookup;
    struct {
      /** 0 if the question was answered. */
      int status;
      /** Number of entries. */
      uint16_t count;
    } entries;
  };
};

/**
 * @brief Takes an event.
 *
 * @param event Event, valid during the call only.
 * @param arg Argument given with the function.
 */
typedef void pbl_bt_phonebook_event_fn(const struct pbl_bt_phonebook_event *event, void *arg);

/** @brief Another taker of the events. */
struct pbl_bt_phonebook_listener {
  /** Called with every event, after the function given to @ref pbl_bt_phonebook_init. */
  pbl_bt_phonebook_event_fn *fn;
  /** Argument for @c fn. */
  void *arg;
  /** @cond INTERNAL_HIDDEN */
  struct pbl_bt_phonebook_listener *next;
  /** @endcond */
};

/** @brief State of the phone book. */
struct pbl_bt_phonebook_status {
  /** Whether the phone book of the peer is connected. */
  bool connected;
  /** Whether a sync is under way. */
  bool syncing;
  /** Whether syncs are held back. */
  bool paused;
  /** Whether a peer is served: @c addr. */
  bool peer;
  /** Address of the peer that is served, @ref PBL_BT_PHONEBOOK_ADDR_LEN bytes. */
  uint8_t addr[PBL_BT_PHONEBOOK_ADDR_LEN];
  /**
   * Numbers the copy of that peer has, or the newest copy without a peer. A sync under way
   * does not count until it is done.
   */
  unsigned int numbers;
};

/**
 * @brief Initialize the phone book.
 *
 * Call it once the file system of the copy is mounted and the host and the Classic link are
 * initialized, before the host starts.
 *
 * @param fn Called with the events, or @c nullptr.
 * @param arg Argument for @p fn.
 * @return 0, @c -EIO if the host refuses the profile, or the negative errno of reading the
 *         copies, which then count as empty until a sync.
 */
int pbl_bt_phonebook_init(pbl_bt_phonebook_event_fn *fn, void *arg);

/**
 * @brief Add a taker of the events. Call it before the host starts.
 *
 * @param listener Listener, which has to stay valid.
 */
void pbl_bt_phonebook_listener_register(struct pbl_bt_phonebook_listener *listener);

/**
 * @brief Disconnect from the phone book of the peer. It connects again with the next link.
 *
 * @return 0, @c -ENOTCONN if it is not connected, @c -EIO if the host refuses.
 */
int pbl_bt_phonebook_disconnect(void);

/**
 * @brief Compare the copy with the phone book of the peer, and copy it again if they differ.
 *
 * The contacts are read, where a connection only asks how many there are.
 *
 * @return 0 if it will, with a @ref PBL_BT_PHONEBOOK_EVENT_UP_TO_DATE or a
 *         @ref PBL_BT_PHONEBOOK_EVENT_SYNC_DONE to follow, the latter also if the peer could
 *         not be asked or went meanwhile; @c -ENOTCONN if the phone book is not connected.
 */
int pbl_bt_phonebook_sync(void);

/**
 * @brief Hold syncs back, or let them go on.
 *
 * A sync writes to the file system for seconds, which what else the device does may not stand,
 * as the audio of a call. A sync asked for meanwhile starts when they are let go on. One under
 * way is stopped, what it wrote is dropped, and it is done again then.
 *
 * @param pause Whether to hold them back.
 */
void pbl_bt_phonebook_pause(bool pause);

/**
 * @brief Find the name that goes with a number.
 *
 * A number of the copy matches if it is equal as dialled, without spaces and the like, or if
 * one of the two is the other with the code of a country in front, as
 * @c pbl_vcard_number_same tells; an equal one goes first. Numbers that only share their last
 * digits do not match.
 *
 * @param addr Address of the peer whose contacts to look in, as the one a call is on, or
 *        @c nullptr for those of any peer.
 * @param number Number.
 * @param name Where to write the name, if the copy has it.
 * @param len Room for the name and its terminator: @ref PBL_BT_PHONEBOOK_NAME_MAX + 1 for any
 *        name, a longer one is cut.
 * @param search Whether to ask the peer if the copy does not have the number: only the peer
 *        given is asked, or the one that is served without one.
 * @return 0 if the copy has it, @c -ENOENT if it does not, or if the number has no digit, or
 *         @c -EINPROGRESS if it does not and a @ref PBL_BT_PHONEBOOK_EVENT_LOOKUP follows, once
 *         the peer has been asked. One number waits for the peer at a time: a new one takes the
 *         place of the one waiting.
 */
int pbl_bt_phonebook_lookup(const uint8_t *addr, const char *number, char *name, size_t len,
                            bool search);

/**
 * @brief Remove the copy of the phone book of a peer.
 *
 * For when the peer is forgotten, as when its bond is deleted: its contacts are not to stay.
 * A sync of that peer under way ends as failed. The copy is made again by the next sync, if
 * the peer still gives its phone book.
 *
 * @param addr Address of the peer, or @c nullptr for every copy.
 * @return 0, also if there was no copy, or the negative errno of the file system.
 */
int pbl_bt_phonebook_clear(const uint8_t *addr);

/**
 * @brief Ask the peer how many entries one of its phone books has.
 *
 * @param book "pb" for the contacts, or a call history: "ich" incoming, "och" outgoing, "mch"
 *        missed, "cch" all.
 * @return 0 if it will, with a @ref PBL_BT_PHONEBOOK_EVENT_ENTRIES to follow, @c -ENOTCONN if
 *         the phone book is not connected.
 */
int pbl_bt_phonebook_entries(const char *book);

/**
 * @brief Get the state of the phone book.
 *
 * @param status Where to write it.
 */
void pbl_bt_phonebook_get_status(struct pbl_bt_phonebook_status *status);

/** @} */
