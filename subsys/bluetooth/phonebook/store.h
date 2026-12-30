/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/vcard/vcard.h>

/*
 * The copies of phone books: a name for each number, in a file of records per copy. There are
 * two files, so two peers each have theirs, and a sync writes to the one that does not hold
 * the copy of its peer, which is used until the new one is whole.
 */

/* Longest name kept, in bytes of UTF-8 */
#define STORE_NAME_MAX PBL_VCARD_NAME_MAX
#define STORE_ADDR_LEN 6U

/* Reads what the files hold. Call it once the file system is mounted. */
int pbl_bt_phonebook__store_init(void);

/* How many numbers the copy of a peer holds, or the newest copy without a peer. */
unsigned int pbl_bt_phonebook__store_count(const uint8_t *addr);

/* Whether there is a copy of the phone book of a peer, as it was when it had size entries. */
bool pbl_bt_phonebook__store_synced(const uint8_t addr[STORE_ADDR_LEN], uint16_t size);

/* Whether it also is as the peer gives it now: digest is of what the peer sends. */
bool pbl_bt_phonebook__store_same(const uint8_t addr[STORE_ADDR_LEN], uint16_t size,
                                  uint32_t digest);

/* Starts a new copy of the phone book of a peer. The one there is stays until this one ends. */
int pbl_bt_phonebook__store_sync_begin(const uint8_t addr[STORE_ADDR_LEN], uint16_t size);

/* The next piece of the phone book. */
void pbl_bt_phonebook__store_sync_data(const uint8_t *data, size_t len);

/* What a sync kept, and what did not fit */
struct pbl_bt_phonebook__sync_result {
  unsigned int contacts;
  unsigned int numbers;
  unsigned int left_out;
};

/*
 * Ends the sync, of a phone book the peer sent with that digest. If it came whole the new copy
 * takes the place of the one the peer had; otherwise it is dropped, and the result is empty.
 */
int pbl_bt_phonebook__store_sync_end(bool whole, uint32_t digest,
                                     struct pbl_bt_phonebook__sync_result *result);

/*
 * The name that goes with a number in the copy of a peer, or in any copy without a peer;
 * -ENOENT if there is none.
 */
int pbl_bt_phonebook__store_lookup(const uint8_t *addr, const char *number,
                                   char name[STORE_NAME_MAX + 1U]);

/* Removes the copy of a peer, or every copy without a peer, and a sync of it under way. */
int pbl_bt_phonebook__store_clear(const uint8_t *addr);
