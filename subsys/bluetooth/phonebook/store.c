/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "store.h"

#include <errno.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/mutex.h>
#include <pbl/util/byteorder.h>
#include <pbl/vcard/vcard.h>

#define FILE_SIZE CONFIG_BT_PHONEBOOK_FILE_SIZE
#define COPIES    2U

#define VERSION  1U
#define COMPLETE 0xa5U
/* Longest number kept, as it is dialled: the end of a longer one */
#define NUMBER_MAX 24U

static const uint8_t s_magic[4] = {'P', 'B', 'C', 'P'};

/* What a file starts with, written once its records are, the last byte after the others */
struct header {
  uint8_t magic[4];
  uint8_t version;
  /* Tells the newer of two copies */
  uint8_t generation;
  uint8_t addr[STORE_ADDR_LEN];
  /* Entries the peer had, records that follow and digest of what the peer sent: little-endian */
  uint8_t size[2];
  uint8_t numbers[2];
  uint8_t digest[4];
  uint8_t complete;
};

/* What each record starts with: the number, as it is dialled, and the name follow */
struct record {
  uint8_t number_len;
  uint8_t name_len;
};

#define RECORD_MAX (sizeof(struct record) + NUMBER_MAX + STORE_NAME_MAX)

struct copy {
  bool valid;
  struct header header;
};

static const char *const s_paths[COPIES] = {
  CONFIG_BT_PHONEBOOK_FILE ".0",
  CONFIG_BT_PHONEBOOK_FILE ".1",
};

static PBL_MUTEX_DEFINE(s_lock);
static struct copy s_copies[COPIES];
/* The records being looked through */
static uint8_t s_read[256];

/* The copy being written, and where */
static bool s_syncing;
static size_t s_target;
static struct pbl_fs_file s_file;
static struct header s_header;
static struct pbl_vcard_parser s_parser;
/* What is not written yet, the size of the file with it, and the first error */
static uint8_t s_pending[256];
static size_t s_pending_len;
static size_t s_file_len;
static int s_error;
/* Cards with a number that was kept, numbers kept and numbers that did not fit */
static unsigned int s_contacts;
static unsigned int s_numbers;
static unsigned int s_left_out;

static bool prv_newer(const struct copy *copy, const struct copy *than) {
  return (int8_t)(copy->header.generation - than->header.generation) > 0;
}

/* The copy of a peer, or the newest one without a peer */
static struct copy *prv_find(const uint8_t *addr) {
  struct copy *found = nullptr;

  for (size_t i = 0U; i < COPIES; i++) {
    struct copy *copy = &s_copies[i];

    if (!copy->valid) {
      continue;
    }
    if (addr != nullptr) {
      if (memcmp(copy->header.addr, addr, STORE_ADDR_LEN) == 0) {
        return copy;
      }
    } else if (found == nullptr || prv_newer(copy, found)) {
      found = copy;
    }
  }

  return found;
}

static int prv_remove(size_t index) {
  const int ret = pbl_fs_unlink(s_paths[index]);

  s_copies[index].valid = false;

  return ret == -ENOENT ? 0 : ret;
}

static int prv_read_header(size_t index) {
  struct copy *copy = &s_copies[index];
  struct pbl_fs_file file;
  ssize_t len;
  int ret;

  copy->valid = false;
  ret = pbl_fs_open(&file, s_paths[index], PBL_FS_O_READ);
  if (ret != 0) {
    return ret == -ENOENT ? 0 : ret;
  }

  len = pbl_fs_read(&file, &copy->header, sizeof(copy->header));
  (void)pbl_fs_close(&file);
  if (len < 0) {
    return (int)len;
  }

  copy->valid = len == sizeof(copy->header) &&
                memcmp(copy->header.magic, s_magic, sizeof(s_magic)) == 0 &&
                copy->header.version == VERSION && copy->header.complete == COMPLETE;
  /* What a sync that never ended left, or what is not a copy */
  if (!copy->valid) {
    return prv_remove(index);
  }

  return 0;
}

int pbl_bt_phonebook__store_init(void) {
  int ret = 0;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_syncing) {
    (void)pbl_fs_close(&s_file);
    s_syncing = false;
  }
  for (size_t i = 0U; i < COPIES; i++) {
    const int one = prv_read_header(i);

    if (ret == 0) {
      ret = one;
    }
  }
  /* A new copy that was whole before the one it replaces was removed */
  if (s_copies[0].valid && s_copies[1].valid &&
      memcmp(s_copies[0].header.addr, s_copies[1].header.addr, STORE_ADDR_LEN) == 0) {
    (void)prv_remove(prv_newer(&s_copies[0], &s_copies[1]) ? 1U : 0U);
  }
  pbl_mutex_unlock(&s_lock);

  return ret;
}

unsigned int pbl_bt_phonebook__store_count(const uint8_t *addr) {
  const struct copy *copy;
  unsigned int count;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  copy = prv_find(addr);
  count = copy != nullptr ? pbl_get_le16(copy->header.numbers) : 0U;
  pbl_mutex_unlock(&s_lock);

  return count;
}

bool pbl_bt_phonebook__store_synced(const uint8_t addr[STORE_ADDR_LEN], uint16_t size) {
  const struct copy *copy;
  bool synced;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  copy = prv_find(addr);
  synced = copy != nullptr && pbl_get_le16(copy->header.size) == size;
  pbl_mutex_unlock(&s_lock);

  return synced;
}

bool pbl_bt_phonebook__store_same(const uint8_t addr[STORE_ADDR_LEN], uint16_t size,
                                  uint32_t digest) {
  const struct copy *copy;
  bool same;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  copy = prv_find(addr);
  same = copy != nullptr && pbl_get_le16(copy->header.size) == size &&
         pbl_get_le32(copy->header.digest) == digest;
  pbl_mutex_unlock(&s_lock);

  return same;
}

static void prv_flush(void) {
  ssize_t len;

  if (s_pending_len == 0U || s_error != 0) {
    return;
  }

  len = pbl_fs_write(&s_file, s_pending, s_pending_len);
  if (len < 0) {
    s_error = (int)len;
  } else if ((size_t)len != s_pending_len) {
    s_error = -EIO;
  }
  s_pending_len = 0U;
}

static void prv_append(const void *data, size_t len) {
  if (s_pending_len + len > sizeof(s_pending)) {
    prv_flush();
  }
  /* After an error the copy is dropped, and nothing empties what is pending */
  if (s_error != 0) {
    return;
  }
  memcpy(&s_pending[s_pending_len], data, len);
  s_pending_len += len;
  s_file_len += len;
}

/* Adds a record, if it fits. Returns whether it did. */
static bool prv_store(const char *number, const char *name) {
  const struct record record = {
    .number_len = (uint8_t)strlen(number),
    .name_len = (uint8_t)strlen(name),
  };
  const size_t len = sizeof(record) + record.number_len + record.name_len;

  if (s_numbers == UINT16_MAX || s_file_len + len > FILE_SIZE) {
    s_left_out++;
    return false;
  }

  prv_append(&record, sizeof(record));
  prv_append(number, record.number_len);
  prv_append(name, record.name_len);
  s_numbers++;

  return true;
}

/* A card ended: each of its numbers goes in once, if it has a name to go with them. */
static void prv_card(const struct pbl_vcard *card, void *arg) {
  char numbers[PBL_VCARD_NUMBERS_MAX][NUMBER_MAX + 1U];
  size_t num_numbers = 0U;
  bool kept = false;

  if (card->name[0] == '\0') {
    return;
  }

  for (size_t i = 0U; i < card->num_numbers; i++) {
    char *number = numbers[num_numbers];
    bool twice = false;

    if (pbl_vcard_number_dialled(card->numbers[i], number, NUMBER_MAX) == 0U) {
      continue;
    }
    for (size_t j = 0U; j < num_numbers && !twice; j++) {
      twice = pbl_vcard_number_same(numbers[j], number);
    }
    if (twice) {
      continue;
    }
    num_numbers++;

    if (prv_store(number, card->name)) {
      kept = true;
    }
  }
  if (kept) {
    s_contacts++;
  }
}

/* Leaves the copy being written, and removes what there is of it. */
static void prv_abandon(void) {
  (void)pbl_fs_close(&s_file);
  (void)prv_remove(s_target);
  s_syncing = false;
}

int pbl_bt_phonebook__store_sync_begin(const uint8_t addr[STORE_ADDR_LEN], uint16_t size) {
  const struct copy *newest;
  const struct copy *copy;
  int ret;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_syncing) {
    prv_abandon();
  }

  /* Not over the copy of the peer; else over no copy, or over the older one */
  newest = prv_find(nullptr);
  copy = prv_find(addr);
  if (copy != nullptr) {
    s_target = copy == &s_copies[0] ? 1U : 0U;
  } else if (!s_copies[0].valid || !s_copies[1].valid) {
    s_target = s_copies[0].valid ? 1U : 0U;
  } else {
    s_target = newest == &s_copies[0] ? 1U : 0U;
  }

  s_header = (struct header){
    .version = VERSION,
    .generation = (uint8_t)(newest != nullptr ? newest->header.generation + 1U : 0U),
    .complete = COMPLETE,
  };
  memcpy(s_header.magic, s_magic, sizeof(s_magic));
  memcpy(s_header.addr, addr, sizeof(s_header.addr));
  pbl_put_le16(size, s_header.size);

  ret = prv_remove(s_target);
  if (ret == 0) {
    ret = pbl_fs_open(&s_file, s_paths[s_target], PBL_FS_O_WRITE | PBL_FS_O_CREATE);
  }
  if (ret == 0) {
    /* The header goes in last */
    ret = pbl_fs_truncate(&s_file, FILE_SIZE);
    if (ret == 0 && pbl_fs_seek(&s_file, sizeof(s_header), PBL_FS_SEEK_SET) < 0) {
      ret = -EIO;
    }
    if (ret != 0) {
      (void)pbl_fs_close(&s_file);
      (void)prv_remove(s_target);
    }
  }
  if (ret == 0) {
    pbl_vcard_parser_init(&s_parser, prv_card, nullptr);
    s_pending_len = 0U;
    s_file_len = sizeof(s_header);
    s_error = 0;
    s_contacts = 0U;
    s_numbers = 0U;
    s_left_out = 0U;
    s_syncing = true;
  }
  pbl_mutex_unlock(&s_lock);

  return ret;
}

void pbl_bt_phonebook__store_sync_data(const uint8_t *data, size_t len) {
  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_syncing) {
    pbl_vcard_parser_feed(&s_parser, data, len);
  }
  pbl_mutex_unlock(&s_lock);
}

/* Writes the header of the copy that was written, its last byte in a write of its own. */
static int prv_complete(void) {
  const size_t len = offsetof(struct header, complete);
  const uint8_t *header = (const uint8_t *)&s_header;

  prv_flush();
  if (s_error != 0) {
    return s_error;
  }

  if (pbl_fs_seek(&s_file, 0, PBL_FS_SEEK_SET) < 0 ||
      pbl_fs_write(&s_file, header, len) != (ssize_t)len ||
      pbl_fs_write(&s_file, &header[len], 1U) != 1) {
    return -EIO;
  }

  return 0;
}

int pbl_bt_phonebook__store_sync_end(bool whole, uint32_t digest,
                                     struct pbl_bt_phonebook__sync_result *result) {
  struct copy *old;
  int ret = 0;

  *result = (struct pbl_bt_phonebook__sync_result){0};

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (!s_syncing) {
    pbl_mutex_unlock(&s_lock);
    return -EINVAL;
  }

  if (whole) {
    pbl_vcard_parser_finish(&s_parser);
    pbl_put_le16((uint16_t)s_numbers, s_header.numbers);
    pbl_put_le32(digest, s_header.digest);
    ret = prv_complete();
  }
  if (!whole || ret != 0) {
    prv_abandon();
    pbl_mutex_unlock(&s_lock);
    return ret;
  }

  ret = pbl_fs_close(&s_file);
  s_syncing = false;
  if (ret != 0) {
    (void)prv_remove(s_target);
    pbl_mutex_unlock(&s_lock);
    return ret;
  }

  /* The new copy counts from here on, and the one it replaces goes */
  old = prv_find(s_header.addr);
  if (old != nullptr) {
    (void)prv_remove((size_t)(old - s_copies));
  }
  s_copies[s_target] = (struct copy){.valid = true, .header = s_header};
  *result = (struct pbl_bt_phonebook__sync_result){
    .contacts = s_contacts,
    .numbers = s_numbers,
    .left_out = s_left_out,
  };
  pbl_mutex_unlock(&s_lock);

  return 0;
}

/*
 * Looks a number up in a copy, going through its records once: an equal number goes before one
 * that is only the same, and the last of them before the others. Returns whether it was found.
 */
static bool prv_lookup(const struct copy *copy, const char *number,
                       char name[STORE_NAME_MAX + 1U]) {
  const size_t index = (size_t)(copy - s_copies);
  unsigned int left = pbl_get_le16(copy->header.numbers);
  struct pbl_fs_file file;
  char other[NUMBER_MAX + 1U];
  size_t have = 0U;
  size_t at = 0U;
  bool more = true;
  bool equal = false;
  bool found = false;

  if (pbl_fs_open(&file, s_paths[index], PBL_FS_O_READ) != 0) {
    return false;
  }
  if (pbl_fs_seek(&file, sizeof(struct header), PBL_FS_SEEK_SET) < 0) {
    left = 0U;
  }

  while (left > 0U) {
    struct record record;
    const char *text;
    bool is_equal;

    if (have - at < RECORD_MAX && more) {
      ssize_t len;

      memmove(s_read, &s_read[at], have - at);
      have -= at;
      at = 0U;
      len = pbl_fs_read(&file, &s_read[have], sizeof(s_read) - have);
      more = len > 0;
      have += more ? (size_t)len : 0U;
    }

    if (have - at < sizeof(record)) {
      break;
    }
    memcpy(&record, &s_read[at], sizeof(record));
    if (record.number_len > NUMBER_MAX || record.name_len > STORE_NAME_MAX ||
        have - at < sizeof(record) + record.number_len + record.name_len) {
      break;
    }
    text = (const char *)&s_read[at + sizeof(record)];
    at += sizeof(record) + record.number_len + record.name_len;
    left--;

    memcpy(other, text, record.number_len);
    other[record.number_len] = '\0';
    is_equal = strcmp(other, number) == 0;
    if (is_equal || (!equal && pbl_vcard_number_same(other, number))) {
      memcpy(name, &text[record.number_len], record.name_len);
      name[record.name_len] = '\0';
      equal = is_equal;
      found = true;
    }
  }
  (void)pbl_fs_close(&file);

  return found;
}

int pbl_bt_phonebook__store_lookup(const uint8_t *addr, const char *number,
                                   char name[STORE_NAME_MAX + 1U]) {
  char dialled[NUMBER_MAX + 1U];
  const struct copy *copy;
  bool found = false;

  if (pbl_vcard_number_dialled(number, dialled, NUMBER_MAX) == 0U) {
    return -ENOENT;
  }

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  copy = prv_find(addr);
  if (copy != nullptr) {
    found = prv_lookup(copy, dialled, name);
  }
  /* Without a peer, the other copy too */
  if (!found && addr == nullptr && copy != nullptr) {
    copy = copy == &s_copies[0] ? &s_copies[1] : &s_copies[0];
    found = copy->valid && prv_lookup(copy, dialled, name);
  }
  pbl_mutex_unlock(&s_lock);

  return found ? 0 : -ENOENT;
}

int pbl_bt_phonebook__store_clear(const uint8_t *addr) {
  int ret = 0;

  pbl_mutex_lock(&s_lock, PBL_FOREVER);
  if (s_syncing && (addr == nullptr || memcmp(s_header.addr, addr, STORE_ADDR_LEN) == 0)) {
    prv_abandon();
  }
  for (size_t i = 0U; i < COPIES; i++) {
    const struct copy *copy = &s_copies[i];

    if (copy->valid && (addr == nullptr || memcmp(copy->header.addr, addr, STORE_ADDR_LEN) == 0)) {
      const int one = prv_remove(i);

      if (ret == 0) {
        ret = one;
      }
    }
  }
  pbl_mutex_unlock(&s_lock);

  return ret;
}
