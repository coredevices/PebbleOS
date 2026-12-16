/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "raw_iter.h"

#include <errno.h>
#include <string.h>
#include <time.h>

#include <pbl/crc/crc.h>
#include <pbl/fs/fs.h>
#include <pbl/fs/pfs.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/settings/settings.h>
#include <pbl/task_wdt/task_wdt.h>
#include <pbl/util/math.h>

PBL_LOG_MODULE_DEFINE(settings, CONFIG_SETTINGS_LOG_LEVEL);

static struct pbl_settings_watch *s_watches;

static int bootup_check(struct pbl_settings_file *file);
static int compute_stats(struct pbl_settings_file *file);
static int prv_recover(struct pbl_settings_file *file);
static int prv_heal_time32(struct pbl_settings_file *file);

static bool file_hdr_is_uninitialized(struct pbl_settings_file_hdr *file_hdr) {
  return (file_hdr->magic == 0xffffffff) && (file_hdr->version == 0xffff) &&
         (file_hdr->flags == 0xffff);
}

static int prv_close_and_remove(struct pbl_settings_file *file, const char *name) {
  pbl_fs_close(&file->iter.file);
  pbl_free(file->name);
  file->name = nullptr;
  return pbl_fs_unlink(name);
}

static time_t utc_time(void) {
  return pbl_realtime();
}

// Version 1 files stay readable by earlier firmware, so files only move to version 2 once a
// record time needs it.
static uint16_t prv_version_for_time(time_t t) {
  return pbl_settings__time_fits_time32(t) ? SETTINGS_FILE_VERSION_TIME32 : SETTINGS_FILE_VERSION;
}

// Nearest time a version 1 file holds, at most max
static time_t prv_clamp_time32(time_t t, time_t max) {
  return (t < 0) ? 0 : PBL_MIN(t, max);
}

static int prv_open(struct pbl_settings_file *file, const char *name, int max_used_space,
                    int alloc_used_space, int min_alloc_used_space, uint16_t new_version) {
  // Making the max_space_total at least a little bit larger than the
  // alloc_used_space allows us to avoid thrashing. Without it, if
  // max_space_total == alloc_used_space, then if the file is full, changing a
  // single value would force the whole file to be rewritten- every single
  // time! It's probably worth it to "waste" a bit of flash space to avoid
  // this pathological case.
  int max_space_total = pbl_fs_pfs_optimal_size(name, alloc_used_space * 12 / 10);
  if (max_space_total < 0) {
    return max_space_total;
  }

  struct pbl_fs_file fs_file;
  int ret = pbl_fs_open(&fs_file, name, PBL_FS_O_RDWR | PBL_FS_O_CREATE);
  if ((ret == 0) && (pbl_fs_size(&fs_file) == 0)) {
    ret = pbl_fs_truncate(&fs_file, max_space_total);
    if (ret < 0) {
      pbl_fs_close(&fs_file);
    }
  }

  // Someone didn't use a mutex. There could already be silent corruption.
  PBL_ASSERT(ret != -EBUSY, "Settings file %s is already open", name);
  if (ret < 0) {
    PBL_LOG_ERR("Could not open settings file '%s', %d", name, ret);
    return ret;
  }

  *file = (struct pbl_settings_file){
    .name = pbl_strdup_check(name),
    .max_used_space = max_used_space,
    .alloc_used_space = alloc_used_space,
    .min_alloc_used_space = min_alloc_used_space,
    .max_space_total = max_space_total,
  };

  ret = pbl_settings__raw_iter_init(&file->iter, &fs_file, file->name);
  if (ret < 0) {
    pbl_settings_close(file);
    return ret;
  }

  struct pbl_settings_file_hdr file_hdr = file->iter.file_hdr;
  if (file_hdr_is_uninitialized(&file_hdr)) {
    // Newly created file, create & write out header.
    memcpy(&file_hdr.magic, SETTINGS_FILE_MAGIC, sizeof(file_hdr.magic));
    file_hdr.version = new_version;
    ret = pbl_settings__raw_iter_write_file_header(&file->iter, &file_hdr);
    if (ret < 0) {
      pbl_settings_close(file);
      return ret;
    }
  }

  if (memcmp(&file_hdr.magic, SETTINGS_FILE_MAGIC, sizeof(file_hdr.magic)) != 0) {
    PBL_LOG_ERR("Attempted to open %s, not a settings file. Removing and recreating.", name);
    int rv = prv_close_and_remove(file, name);
    if (rv < 0) {
      PBL_LOG_ERR("Could not remove corrupt settings file %s: %d", name, rv);
      return rv;
    }
    return prv_open(file, name, max_used_space, alloc_used_space, min_alloc_used_space,
                    new_version);
  }

  if (file_hdr.version < SETTINGS_FILE_VERSION_TIME32 || file_hdr.version > SETTINGS_FILE_VERSION) {
    PBL_LOG_WRN("Unrecognized version %d for file %s, removing...", file_hdr.version, name);
    int rv = prv_close_and_remove(file, name);
    if (rv < 0) {
      PBL_LOG_ERR("Could not remove old-version settings file %s: %d", name, rv);
      return rv;
    }
    return prv_open(file, name, max_used_space, alloc_used_space, min_alloc_used_space,
                    new_version);
  }

  // For growable files, adopt the actual file size before bootup_check so that
  // any compaction during recovery uses the correct allocation size: larger once grown, smaller
  // if created with a smaller initial size, whose end writes must not run past.
  int actual_size = pbl_fs_size(&file->iter.file);
  if (alloc_used_space < max_used_space && actual_size != max_space_total) {
    file->alloc_used_space = actual_size * 10 / 12;
    file->max_space_total = actual_size;
  }

  ret = bootup_check(file);
  if (ret < 0) {
    PBL_LOG_ERR(
        "Bootup check failed (%d"
        "), not good. "
        "Attempting to recover by deleting %s...",
        ret, name);
    int rv = prv_close_and_remove(file, name);
    if (rv < 0) {
      PBL_LOG_ERR("Could not remove settings file %s: %d", name, rv);
      return rv;
    }
    return prv_open(file, name, max_used_space, alloc_used_space, min_alloc_used_space,
                    new_version);
  }

  // There's a chance that the caller increased the desired size of the settings file since
  // the file was originally created (i.e. the file was created in an earlier version of the
  // firmware). If we detect that situation, let's re-write the file to the new larger requested
  // size.
  if (alloc_used_space >= max_used_space && actual_size < max_space_total) {
    PBL_LOG_DBG("Re-writing settings file %s to increase its size from %d to %d.", name,
                actual_size, max_space_total);
    ret = pbl_settings_rewrite_filtered(file, nullptr, nullptr);
    if (ret < 0) {
      PBL_LOG_ERR("Could not resize file %s: %d", name, ret);
      if (file->name == nullptr) {
        return ret;
      }
      // Still open at its size: the next compaction tries to resize it again.
      file->max_space_total = actual_size;
    }
  }

  ret = compute_stats(file);
  if (ret < 0) {
    pbl_settings_close(file);
    return ret;
  }

  return 0;
}

int pbl_settings_open(struct pbl_settings_file *file, const char *name, int max_used_space) {
  int ret = prv_open(file, name, max_used_space, max_used_space, max_used_space,
                     prv_version_for_time(utc_time()));
  if (ret < 0) {
    return ret;
  }
  return prv_heal_time32(file);
}

int pbl_settings_open_growable(struct pbl_settings_file *file, const char *name, int max_used_space,
                               int initial_alloc_size) {
  // prv_grow doubles alloc_used_space; a zero seed would loop forever.
  PBL_ASSERTN(initial_alloc_size > 0);
  int ret = prv_open(file, name, max_used_space, initial_alloc_size, initial_alloc_size,
                     prv_version_for_time(utc_time()));
  if (ret < 0) {
    return ret;
  }
  return prv_heal_time32(file);
}

void pbl_settings_close(struct pbl_settings_file *file) {
  pbl_settings__raw_iter_deinit(&file->iter);
  pbl_free(file->name);
  file->name = nullptr;
}

static int record_size(struct pbl_settings_file *file, struct pbl_settings_record_hdr *hdr) {
  return pbl_settings__raw_iter_hdr_size(&file->iter) + hdr->key_len + hdr->val_len;
}

// Flags are stored in flash the inverse of how you might normally expect- a
// zero denotes that the flag is set, a 1 means it is not. This is because our
// flash chip is NOR flash, and thus is all 1's by default.
// Once setting a flag, we cannot unset it.
static void set_flag(struct pbl_settings_record_hdr *hdr, uint8_t flags) {
  hdr->flags &= ~flags;
}
static void clear_flag(struct pbl_settings_record_hdr *hdr, uint8_t flags) {
  hdr->flags |= flags;
}
static bool flag_is_set(struct pbl_settings_record_hdr *hdr, uint8_t flags) {
  return (hdr->flags & flags) == 0;
}

// Records have 4 possible states:
// - EOF marker: Header is all 1s
// - partially_written: Some bits in the header have been changed to 0s, but
//     the entire record has not been completely written yet. Records in this
//     state are removed on bootup, since they are in an indeterminate state.
// - written: The typical state for a record. == !partially_written
// - partially_overwritten: This record has been superseded by another, which
//     we are currently in the process of writing out to flash. Records in
//     this state are restored on bootup.
// - overwritten: This record has been superseded by another, which has been
//     completely written out to flash. We skip over and ignore overwritten
//     records.
static bool partially_written(struct pbl_settings_record_hdr *hdr) {
  return !flag_is_set(hdr, SETTINGS_FLAG_WRITE_COMPLETE);
}
static bool partially_overwritten(struct pbl_settings_record_hdr *hdr) {
  return flag_is_set(hdr, SETTINGS_FLAG_OVERWRITE_STARTED) &&
         !flag_is_set(hdr, SETTINGS_FLAG_OVERWRITE_COMPLETE);
}
static bool overwritten(struct pbl_settings_record_hdr *hdr) {
  return flag_is_set(hdr, SETTINGS_FLAG_OVERWRITE_STARTED) &&
         flag_is_set(hdr, SETTINGS_FLAG_OVERWRITE_COMPLETE);
}

static bool deleted(struct pbl_settings_record_hdr *hdr) {
  return hdr->val_len == 0;
}

static int compute_stats(struct pbl_settings_file *file) {
  int ret;

  file->dead_space = 0;
  file->used_space = 0;
  file->last_modified = 0;
  file->used_space += sizeof(struct pbl_settings_file_hdr);
  file->used_space += pbl_settings__raw_iter_hdr_size(&file->iter); // EOF Marker
  for (ret = pbl_settings__raw_iter_begin(&file->iter);
       (ret == 0) && !pbl_settings__raw_iter_end(&file->iter);
       ret = pbl_settings__raw_iter_next(&file->iter)) {
    if (overwritten(&file->iter.hdr) || deleted(&file->iter.hdr)) {
      file->dead_space += record_size(file, &file->iter.hdr);
    } else {
      file->used_space += record_size(file, &file->iter.hdr);
    }
    if (file->iter.hdr.last_modified > file->last_modified) {
      file->last_modified = file->iter.hdr.last_modified;
    }
  }

  return ret;
}

static int prv_hdr_size(uint16_t version) {
  return (version == SETTINGS_FILE_VERSION_TIME32) ? sizeof(struct pbl_settings__record_hdr_time32)
                                                   : sizeof(struct pbl_settings__record_hdr_time64);
}

// Records a rewrite copies
struct prv_live_records {
  int count;
  int max_key_val_len;
  // All their times fit a version 1 file
  bool time32;
};

static int prv_scan_live_records(struct pbl_settings_file *file, struct prv_live_records *live) {
  *live = (struct prv_live_records){.time32 = true};
  int ret;

  for (ret = pbl_settings__raw_iter_begin(&file->iter);
       (ret == 0) && !pbl_settings__raw_iter_end(&file->iter);
       ret = pbl_settings__raw_iter_next(&file->iter)) {
    struct pbl_settings_record_hdr *hdr = &file->iter.hdr;
    if (partially_written(hdr)) {
      break;
    }
    if (overwritten(hdr) || deleted(hdr)) {
      continue;
    }
    live->count++;
    live->max_key_val_len = PBL_MAX(live->max_key_val_len, hdr->key_len + hdr->val_len);
    if (!pbl_settings__time_fits_time32(hdr->last_modified)) {
      live->time32 = false;
    }
  }

  return ret;
}

// Space the live records and the end marker take in a file of the given version
static int prv_used_space_at(const struct pbl_settings_file *file,
                             const struct prv_live_records *live, uint16_t version) {
  const int growth = prv_hdr_size(version) - pbl_settings__raw_iter_hdr_size(&file->iter);
  return file->used_space + (live->count + 1) * growth;
}

// Smallest doubling of the allocation that holds needed bytes
static int prv_alloc_for(const struct pbl_settings_file *file, int needed) {
  if (needed > file->max_used_space) {
    return -ENOSPC;
  }
  int alloc = file->alloc_used_space;
  while (alloc < needed) {
    alloc = PBL_MIN(alloc * 2, file->max_used_space);
  }
  return alloc;
}

// Opens an empty file that replaces file once prv_commit() closes it. It borrows the name of file.
static int prv_open_replacement(struct pbl_settings_file *new_file,
                                const struct pbl_settings_file *file, uint16_t version,
                                int alloc_used_space) {
  int max_space_total = pbl_fs_pfs_optimal_size(file->name, alloc_used_space * 12 / 10);
  if (max_space_total < 0) {
    return max_space_total;
  }

  struct pbl_fs_file fs_file;
  int ret = pbl_fs_open(&fs_file, file->name, PBL_FS_O_REPLACE | PBL_FS_O_READ);
  if (ret < 0) {
    return ret;
  }

  ret = pbl_fs_truncate(&fs_file, max_space_total);
  if (ret < 0) {
    pbl_fs_discard(&fs_file);
    return ret;
  }

  *new_file = (struct pbl_settings_file){
    .name = file->name,
    .max_used_space = file->max_used_space,
    .alloc_used_space = alloc_used_space,
    .min_alloc_used_space = file->min_alloc_used_space,
    .max_space_total = max_space_total,
    .replacing = true,
  };

  ret = pbl_settings__raw_iter_init(&new_file->iter, &fs_file, new_file->name);
  if (ret < 0) {
    pbl_fs_discard(&new_file->iter.file);
    return ret;
  }

  struct pbl_settings_file_hdr file_hdr = new_file->iter.file_hdr;
  memcpy(&file_hdr.magic, SETTINGS_FILE_MAGIC, sizeof(file_hdr.magic));
  file_hdr.version = version;
  ret = pbl_settings__raw_iter_write_file_header(&new_file->iter, &file_hdr);
  if (ret < 0) {
    pbl_fs_discard(&new_file->iter.file);
    return ret;
  }

  ret = compute_stats(new_file);
  if (ret < 0) {
    pbl_fs_discard(&new_file->iter.file);
    return ret;
  }

  return 0;
}

// Replaces file by new_file and reopens it. On failure the file is closed.
static int prv_commit(struct pbl_settings_file *file, struct pbl_settings_file *new_file) {
  const int max_used_space = new_file->max_used_space;
  const int alloc_used_space = new_file->alloc_used_space;
  const int min_alloc_used_space = new_file->min_alloc_used_space;
  const uint16_t version = new_file->iter.file_hdr.version;
  char *name = file->name;

  file->name = nullptr;
  pbl_settings__raw_iter_deinit(&file->iter);
  // Closing the new file clears its temp flag: after a reboot before that we
  // read the old file, and the new one after it.
  pbl_settings__raw_iter_deinit(&new_file->iter);

  int ret = prv_open(file, name, max_used_space, alloc_used_space, min_alloc_used_space, version);
  pbl_free(name);

  return ret;
}

static int prv_copy_records(struct pbl_settings_file *file, struct pbl_settings_file *new_file,
                            uint8_t *kv_buf, pbl_settings_filter_cb_t filter_cb, void *context) {
  int ret = pbl_settings__raw_iter_begin(&new_file->iter);
  if (ret < 0) {
    return ret;
  }
  // Sampled once: the clock can change during the copy
  const time_t max_time32 = prv_clamp_time32(utc_time(), (time_t)UINT32_MAX - 1);

  for (ret = pbl_settings__raw_iter_begin(&file->iter);
       (ret == 0) && !pbl_settings__raw_iter_end(&file->iter);
       ret = pbl_settings__raw_iter_next(&file->iter)) {
    struct pbl_settings_record_hdr *hdr = &file->iter.hdr;
    if (partially_written(hdr)) {
      // Left by a reboot or a failure in the middle of writing a new record.
      // It is always the last record, since the file is recovered before
      // anything is written after it, so no data is lost here.
      break;
    }
    if (overwritten(hdr) || deleted(hdr)) {
      continue;
    }
    if (partially_overwritten(hdr)) {
      // The only case where we should hit this is if we are compacting a file
      // which has a record which was in the middle of being overwritten, but
      // the write of the new record didn't finish. There should only ever be
      // one such record, and we shouldn't ever hit this if writing the new
      // record actually completed, since we check for this case in
      // cleanup_partial_transactions().
      clear_flag(hdr, SETTINGS_FLAG_OVERWRITE_STARTED);
    }

    // Read key+val in a single PFS call; key occupies the first key_len bytes.
    ret = pbl_settings__raw_iter_read_key_val(&file->iter, kv_buf);
    if (ret < 0) {
      return ret;
    }
    uint8_t *key = kv_buf;
    uint8_t *val = kv_buf + hdr->key_len;

    // Include in re-written file if it passes the filter
    if (filter_cb && !filter_cb(key, hdr->key_len, val, hdr->val_len, context)) {
      continue;
    }

    struct pbl_settings_record_hdr new_hdr = *hdr;
    if (new_file->iter.file_hdr.version == SETTINGS_FILE_VERSION_TIME32 &&
        !pbl_settings__time_fits_time32(new_hdr.last_modified)) {
      // Only when healing a file once the clock fits: such times are in the future
      new_hdr.last_modified = prv_clamp_time32(new_hdr.last_modified, max_time32);
    }
    ret = pbl_settings__raw_iter_write_header(&new_file->iter, &new_hdr);
    if (ret < 0) {
      return ret;
    }
    ret = pbl_settings__raw_iter_write_key_val(&new_file->iter, kv_buf);
    if (ret < 0) {
      return ret;
    }
    ret = pbl_settings__raw_iter_next(&new_file->iter);
    if (ret < 0) {
      return ret;
    }
  }

  return ret;
}

static int prv_rewrite_filtered(struct pbl_settings_file *file, uint8_t *kv_buf,
                                pbl_settings_filter_cb_t filter_cb, void *context,
                                uint16_t version) {
  struct pbl_settings_file new_file;
  int ret = prv_open_replacement(&new_file, file, version, file->alloc_used_space);
  if (ret < 0) {
    PBL_LOG_ERR("Could not open the file to rewrite %s into: %d", file->name, ret);
    return ret;
  }

  ret = prv_copy_records(file, &new_file, kv_buf, filter_cb, context);
  if (ret < 0) {
    PBL_LOG_ERR("Could not rewrite settings file %s: %d", file->name, ret);
    pbl_fs_discard(&new_file.iter.file);
    return ret;
  }

  return prv_commit(file, &new_file);
}

// Rewrites a file whose live records were scanned into live
static int prv_rewrite_live(struct pbl_settings_file *file, const struct prv_live_records *live,
                            pbl_settings_filter_cb_t filter_cb, void *context, uint16_t version) {
  // One reusable buffer for key+val per record, sized to the largest record
  // rather than the worst case: a ~2 KiB allocation can fail on a fragmented
  // kernel heap, and then every write to a full file fails too.
  uint8_t *kv_buf = pbl_malloc(PBL_MAX(live->max_key_val_len, 1));
  if (!kv_buf) {
    PBL_LOG_ERR("Could not allocate a buffer to compact settings file %s", file->name);
    return -ENOMEM;
  }

  // A 1 MiB grow can take many seconds of pure flash erase + write time.
  pbl_task_wdt_suspend(60 * 1000);
  const int ret = prv_rewrite_filtered(file, kv_buf, filter_cb, context, version);
  pbl_task_wdt_resume();

  pbl_free(kv_buf);

  return ret;
}

// Rewrites a file at min_version or above. A version 2 file goes back to version 1, readable by
// earlier firmware, once its record times, the current time and t fit it.
static int prv_rewrite_filtered_version(struct pbl_settings_file *file,
                                        pbl_settings_filter_cb_t filter_cb, void *context,
                                        uint16_t min_version, time_t t) {
  int ret = prv_recover(file);
  if (ret < 0) {
    return ret;
  }

  struct prv_live_records live;
  ret = prv_scan_live_records(file, &live);
  if (ret < 0) {
    return ret;
  }

  uint16_t version = PBL_MAX(file->iter.file_hdr.version, min_version);
  if (min_version == SETTINGS_FILE_VERSION_TIME32 && live.time32 &&
      pbl_settings__time_fits_time32(utc_time()) && pbl_settings__time_fits_time32(t)) {
    version = SETTINGS_FILE_VERSION_TIME32;
  }

  return prv_rewrite_live(file, &live, filter_cb, context, version);
}

// A file upgraded while the clock was past 2106 goes back to version 1 once the clock is
// corrected, so that a downgrade keeps it. Record times past 2106 are in the future by then and
// are clamped to the current time.
static int prv_heal_time32(struct pbl_settings_file *file) {
  if (file->iter.file_hdr.version == SETTINGS_FILE_VERSION_TIME32 ||
      !pbl_settings__time_fits_time32(utc_time())) {
    return 0;
  }

  PBL_LOG_DBG("Returning settings file %s to 32-bit times", file->name);
  struct prv_live_records live;
  int ret = prv_scan_live_records(file, &live);
  if (ret == 0) {
    ret = prv_rewrite_live(file, &live, nullptr, nullptr, SETTINGS_FILE_VERSION_TIME32);
  }
  if (ret < 0) {
    PBL_LOG_ERR("Could not return %s to 32-bit times: %d", file->name, ret);
    // Still open as version 2, unless reopening it failed
    return (file->name == nullptr) ? ret : 0;
  }
  return 0;
}

int pbl_settings_rewrite_filtered(struct pbl_settings_file *file,
                                  pbl_settings_filter_cb_t filter_cb, void *context) {
  return prv_rewrite_filtered_version(file, filter_cb, context, SETTINGS_FILE_VERSION_TIME32,
                                      utc_time());
}

void pbl_settings_watch_add(struct pbl_settings_watch *watch) {
  watch->next = s_watches;
  s_watches = watch;
}

// Compacts a file, which keeps room for record time t
static int prv_compact(struct pbl_settings_file *file, time_t t) {
  int ret = prv_recover(file);
  if (ret < 0) {
    return ret;
  }

  // For growable files, drop alloc_used_space toward the floor when live data
  // is much smaller than the current allocation. Without this, a file that
  // burst to e.g. 256 KiB and then idled would hold that flash forever even
  // after the records were deleted, slowly bleeding free PFS space across
  // device lifetime. Aim for the smallest doubling step that leaves ~2x
  // headroom over used_space; the next grow cycle will re-expand if needed.
  const int old_alloc = file->alloc_used_space;
  if (file->alloc_used_space > file->min_alloc_used_space) {
    int target = file->min_alloc_used_space;
    while (target < file->used_space * 2 && target < file->alloc_used_space) {
      target *= 2;
    }
    if (target < file->alloc_used_space) {
      file->alloc_used_space = target;
    }
  }
  ret = prv_rewrite_filtered_version(file, nullptr, nullptr, SETTINGS_FILE_VERSION_TIME32, t);
  if (ret < 0) {
    // A failed rewrite keeps the on-disk file, still at old_alloc, so put the
    // in-memory book-keeping back.
    file->alloc_used_space = old_alloc;
  }
  return ret;
}

int pbl_settings_compact(struct pbl_settings_file *file) {
  return prv_compact(file, utc_time());
}

// Returns 1 on a match, 0 otherwise, or a negative errno.
static int key_matches(struct pbl_settings_raw_iter *iter, const uint8_t *key, int key_len) {
  struct pbl_settings_record_hdr *hdr = &iter->hdr;
  if (key_len != hdr->key_len) {
    return 0;
  }
  if (pbl_crc8_reversed(0, key, key_len) != hdr->key_hash) {
    return 0;
  }
  if (key_len == 0) {
    return 1;
  }
  uint8_t hdr_key[hdr->key_len];
  int ret = pbl_settings__raw_iter_read_key(iter, hdr_key);
  if (ret < 0) {
    return ret;
  }

  return (memcmp(key, hdr_key, hdr->key_len) == 0) ? 1 : 0;
}

static int prv_is_desired_hdr(struct pbl_settings_raw_iter *iter, const uint8_t *key, int key_len) {
  if (overwritten(&iter->hdr) || partially_written(&iter->hdr)) {
    return 0;
  }

  return key_matches(iter, key, key_len);
}

// Returns 1 if found, with the iterator on the record, 0 if not, or a negative errno.
static int search_forward(struct pbl_settings_raw_iter *iter, const uint8_t *key, int key_len) {
  int ret = 0;

  if (pbl_settings__raw_iter_get_current_record_pos(iter) < 0) {
    ret = pbl_settings__raw_iter_begin(iter);
    if (ret < 0) {
      return ret;
    }
  }

  const int resumed_pos = pbl_settings__raw_iter_get_resumed_record_pos(iter);

  // Resume searching at the current record
  for (; (ret == 0) && !pbl_settings__raw_iter_end(iter); ret = pbl_settings__raw_iter_next(iter)) {
    ret = prv_is_desired_hdr(iter, key, key_len);
    if (ret != 0) {
      return ret;
    }
  }
  if (ret < 0) {
    return ret;
  }

  // If we got here, we didn't find it between `resumed_pos` and the last record in the file.
  // Wrap around to the beginning and search until we get to the `resumed_pos`
  for (ret = pbl_settings__raw_iter_begin(iter);
       (ret == 0) && (pbl_settings__raw_iter_get_current_record_pos(iter) < resumed_pos);
       ret = pbl_settings__raw_iter_next(iter)) {
    ret = prv_is_desired_hdr(iter, key, key_len);
    if (ret != 0) {
      return ret;
    }
  }

  return ret;
}

static int cleanup_partial_transactions(struct pbl_settings_file *file) {
  int ret;

  for (ret = pbl_settings__raw_iter_begin(&file->iter);
       (ret == 0) && !pbl_settings__raw_iter_end(&file->iter);
       ret = pbl_settings__raw_iter_next(&file->iter)) {
    if (partially_written(&file->iter.hdr)) {
      // Compact will remove partially written records. We could be smarter,
      // but this is something of an edge case.
      return pbl_settings_compact(file);
    }

    if (file->iter.hdr.val_len > PBL_SETTINGS_VAL_MAX_LEN) {
      PBL_LOG_ERR("Corrupt record in %s at %d", file->name,
                  pbl_settings__raw_iter_get_current_record_pos(&file->iter));
      return -EBADMSG;
    }

    if (!partially_overwritten(&file->iter.hdr)) {
      continue;
    }

    int partially_overwritten_record_pos =
        pbl_settings__raw_iter_get_current_record_pos(&file->iter);
    const int key_len = file->iter.hdr.key_len;
    uint8_t key[key_len];
    ret = pbl_settings__raw_iter_read_key(&file->iter, key);
    if (ret < 0) {
      return ret;
    }
    ret = pbl_settings__raw_iter_next(&file->iter); // Skip the current record
    if (ret < 0) {
      return ret;
    }
    ret = search_forward(&file->iter, key, key_len);
    if (ret < 0) {
      return ret;
    }

    if (ret == 0) {
      // No other file->iter.hdr found, we must have rebooted in the middle of
      // writing the new record. Compacting the file will copy over the
      // previous record while clearing the overwrite bits for us, so that we
      // can still find the previous record. We could be smarter here, but
      // this should happen pretty rarely.
      return pbl_settings_compact(file);
    }

    // The overwrite completed, we just rebooted before getting a chance
    // to flip the completion bit on the previous record. Flip it now so
    // that we don't have to keep checking on every boot.
    ret = pbl_settings__raw_iter_set_current_record_pos(&file->iter,
                                                        partially_overwritten_record_pos);
    if (ret < 0) {
      return ret;
    }
    set_flag(&file->iter.hdr, SETTINGS_FLAG_OVERWRITE_COMPLETE);
    ret = pbl_settings__raw_iter_write_header(&file->iter, &file->iter.hdr);
    if (ret < 0) {
      return ret;
    }
  }

  return ret;
}

static int bootup_check(struct pbl_settings_file *file) {
  return cleanup_partial_transactions(file);
}

// Brings the records back to a consistent state after a write that failed midway.
static int prv_recover(struct pbl_settings_file *file) {
  if (!file->needs_recovery) {
    return 0;
  }

  // Cleared first: the cleanup compacts the file, which recovers it too.
  file->needs_recovery = false;
  int ret = cleanup_partial_transactions(file);
  if (ret < 0) {
    file->needs_recovery = true;
    return ret;
  }

  ret = compute_stats(file);
  if (ret < 0) {
    file->needs_recovery = true;
    return ret;
  }

  return 0;
}

// Returns 1 if found, with the iterator on the record, 0 if not, or a negative errno.
static int prv_find(struct pbl_settings_file *file, const void *key, size_t key_len) {
  int ret = prv_recover(file);
  if (ret < 0) {
    return ret;
  }

  pbl_settings__raw_iter_resume(&file->iter);
  return search_forward(&file->iter, key, key_len);
}

size_t pbl_settings_get_len(struct pbl_settings_file *file, const void *key, size_t key_len) {
  if (prv_find(file, key, key_len) <= 0) {
    return 0;
  }

  return file->iter.hdr.val_len;
}

bool pbl_settings_exists(struct pbl_settings_file *file, const void *key, size_t key_len) {
  return (pbl_settings_get_len(file, key, key_len) > 0);
}

int pbl_settings_get_last_modified(struct pbl_settings_file *file, const void *key, size_t key_len,
                                   time_t *last_modified) {
  int ret = prv_find(file, key, key_len);
  if (ret < 0) {
    return ret;
  }
  if ((ret == 0) || deleted(&file->iter.hdr)) {
    return -ENOENT;
  }
  *last_modified = file->iter.hdr.last_modified;
  return 0;
}

int pbl_settings_get(struct pbl_settings_file *file, const void *key, size_t key_len, void *val_out,
                     size_t val_out_len) {
  int ret = prv_find(file, key, key_len);
  if (ret <= 0) {
    memset(val_out, 0, val_out_len);
    return (ret < 0) ? ret : -ENOENT;
  }
  if (deleted(&file->iter.hdr)) {
    memset(val_out, 0, val_out_len);
    return -ENOENT;
  }
  size_t val_len = file->iter.hdr.val_len;
  if (val_out_len > val_len) {
    memset(val_out, 0, val_out_len);
    return -ERANGE;
  }
  ret = pbl_settings__raw_iter_read_val(&file->iter, val_out, val_out_len);
  if (ret < 0) {
    memset(val_out, 0, val_out_len);
    return ret;
  }

  return 0;
}

int pbl_settings_set_byte(struct pbl_settings_file *file, const void *key, size_t key_len,
                          size_t offset, uint8_t byte) {
  if (key_len > PBL_SETTINGS_KEY_MAX_LEN) {
    return -ERANGE;
  }

  // Find the record
  int ret = prv_find(file, key, key_len);
  if (ret < 0) {
    return ret;
  }
  if ((ret == 0) || (file->iter.hdr.val_len == 0)) {
    return -ENOENT;
  }

  if (offset >= file->iter.hdr.val_len) {
    return -ERANGE;
  }

  return pbl_settings__raw_iter_write_byte(&file->iter, offset, byte);
}

// Grows a file, which keeps room for record time t
static int prv_grow(struct pbl_settings_file *file, int needed_used_space, time_t t) {
  const int new_alloc = prv_alloc_for(file, needed_used_space);
  if (new_alloc < 0) {
    return new_alloc;
  }

  int old_alloc = file->alloc_used_space;
  file->alloc_used_space = new_alloc;
  int ret = prv_rewrite_filtered_version(file, nullptr, nullptr, SETTINGS_FILE_VERSION_TIME32, t);
  if (ret < 0) {
    file->alloc_used_space = old_alloc;
  }
  return ret;
}

static int prv_write_new_record(struct pbl_settings_file *file, struct pbl_settings_record_hdr *hdr,
                                const void *key, const void *val) {
  int ret = pbl_settings__raw_iter_write_header(&file->iter, hdr);
  if (ret < 0) {
    return ret;
  }
  ret = pbl_settings__raw_iter_write_key(&file->iter, key);
  if (ret < 0) {
    return ret;
  }
  ret = pbl_settings__raw_iter_write_val(&file->iter, val);
  if (ret < 0) {
    return ret;
  }

  // Mark the new record as write complete, now that we have completely written
  // out the header, key, and value.
  set_flag(hdr, SETTINGS_FLAG_WRITE_COMPLETE);
  return pbl_settings__raw_iter_write_header(&file->iter, hdr);
}

static int prv_mark_overwritten(struct pbl_settings_file *file, int pos) {
  int ret = pbl_settings__raw_iter_set_current_record_pos(&file->iter, pos);
  if (ret < 0) {
    return ret;
  }
  set_flag(&file->iter.hdr, SETTINGS_FLAG_OVERWRITE_COMPLETE);
  ret = pbl_settings__raw_iter_write_header(&file->iter, &file->iter.hdr);
  if (ret < 0) {
    return ret;
  }
  // A delete was booked as dead space when it was written
  if (!deleted(&file->iter.hdr)) {
    file->dead_space += record_size(file, &file->iter.hdr);
    file->used_space -= record_size(file, &file->iter.hdr);
  }

  return 0;
}

// Rewrite a version 1 file as version 2, so that it can hold 64-bit record times. Fails if the
// larger record headers would not fit.
static int prv_upgrade_to_time64(struct pbl_settings_file *file, int extra_rec_size) {
  struct prv_live_records live;
  int ret = prv_scan_live_records(file, &live);
  if (ret < 0) {
    return ret;
  }
  const int alloc =
      prv_alloc_for(file, prv_used_space_at(file, &live, SETTINGS_FILE_VERSION) + extra_rec_size);
  if (alloc < 0) {
    return alloc;
  }
  const int old_alloc = file->alloc_used_space;
  file->alloc_used_space = alloc;
  PBL_LOG_INFO("Upgrading settings file %s to 64-bit times", file->name);
  ret = prv_rewrite_filtered_version(file, nullptr, nullptr, SETTINGS_FILE_VERSION, 0);
  if (ret < 0) {
    file->alloc_used_space = old_alloc;
  }
  return ret;
}

static void prv_note_rewrite_error(struct pbl_settings_file *file, int err) {
  if (file->rewrite_error == 0) {
    file->rewrite_error = err;
  }
}

// Internal implementation that takes a timestamp parameter
// Note that this operation is designed to be atomic from the perspective of
// an outside observer. That is, either the new value will be completely
// written and returned for all future queries, or, if we reboot/loose power/
// run into an error, then we will continue to return the previous value.
// We should never run into a case where neither value exists.
static int prv_set_record(struct pbl_settings_file *file, const void *key, size_t key_len,
                          const void *val, size_t val_len, time_t timestamp) {
  // Cannot set keys while iterating (Try pbl_settings_rewrite)
  PBL_ASSERTN(file->cur_record_pos == 0);
  if (key_len > PBL_SETTINGS_KEY_MAX_LEN) {
    return -ERANGE;
  }
  if (val_len > PBL_SETTINGS_VAL_MAX_LEN) {
    return -ERANGE;
  }
  int ret = prv_recover(file);
  if (ret < 0) {
    return ret;
  }

  const bool is_delete = (val_len == 0);
  if (file->iter.file_hdr.version == SETTINGS_FILE_VERSION_TIME32 &&
      !pbl_settings__time_fits_time32(timestamp)) {
    if (file->replacing) {
      // A replacement cannot be rewritten before it is committed
      ret = -ENOSPC;
    } else {
      ret = prv_upgrade_to_time64(file, prv_hdr_size(SETTINGS_FILE_VERSION) + key_len + val_len);
    }
    // A full file has no room for wider headers, but a delete must still be able to free space,
    // and a rewrite past 2106 must still copy its records: keep the 32-bit format and clamp the
    // time (UINT32_MAX means unset). Such records keep that time, which is later than any other
    // until the clock gets there.
    const bool clamp =
        is_delete || (file->replacing && !pbl_settings__time_fits_time32(utc_time()));
    if (ret == -ENOSPC && clamp && file->name != nullptr) {
      timestamp = prv_clamp_time32(timestamp, (time_t)UINT32_MAX - 1);
    } else if (ret < 0) {
      return ret;
    }
  }
  int rec_size = pbl_settings__raw_iter_hdr_size(&file->iter) + key_len + val_len;
  if (!is_delete && file->used_space + rec_size > file->max_used_space) {
    return -ENOSPC;
  }
  if (file->used_space + file->dead_space + rec_size > file->max_space_total) {
    if (file->replacing) {
      return -ENOSPC;
    }
    bool needs_growth = (file->used_space + rec_size > file->max_space_total) &&
                        (file->alloc_used_space < file->max_used_space);
    if (needs_growth) {
      ret = prv_grow(file, file->used_space + rec_size, timestamp);
    } else {
      ret = prv_compact(file, timestamp);
    }
    if (ret < 0) {
      return ret;
    }
    // The file may be back to version 1
    rec_size = pbl_settings__raw_iter_hdr_size(&file->iter) + key_len + val_len;
  }

  int overwritten_record = -1;
  // Find an existing record, if any, and mark it as overwrite-in-progress.
  ret = prv_find(file, key, key_len);
  if (ret < 0) {
    return ret;
  }
  if (ret > 0) {
    set_flag(&file->iter.hdr, SETTINGS_FLAG_OVERWRITE_STARTED);
    ret = pbl_settings__raw_iter_write_header(&file->iter, &file->iter.hdr);
    if (ret < 0) {
      return ret;
    }
    overwritten_record = pbl_settings__raw_iter_get_current_record_pos(&file->iter);
  }

  while (!pbl_settings__raw_iter_end(&file->iter)) {
    ret = pbl_settings__raw_iter_next(&file->iter);
    if (ret < 0) {
      return ret;
    }
  }

  // Create and write out a new record. Writing the header transitions us into
  // the write-in-progress state, since at least once of the bits must be
  // flipped from a 1 to a 0 in order for the header to be valid.
  struct pbl_settings_record_hdr new_hdr;
  memset(&new_hdr, 0xff, sizeof(new_hdr));
  new_hdr.last_modified = timestamp;
  new_hdr.key_hash = pbl_crc8_reversed(0, key, key_len);
  new_hdr.key_len = key_len;
  new_hdr.val_len = val_len;

  ret = prv_write_new_record(file, &new_hdr, key, val);
  if (ret < 0) {
    // Nothing can be appended after what was written of the record.
    file->needs_recovery = true;
    return ret;
  }
  if (is_delete) {
    file->dead_space += rec_size;
  } else {
    file->used_space += rec_size;
  }

  // Finally, mark the existing record, if any, as overwritten.
  if ((overwritten_record >= 0) && (prv_mark_overwritten(file, overwritten_record) < 0)) {
    // The new record is stored, and both look valid until the recovery.
    file->needs_recovery = true;
  }

  for (struct pbl_settings_watch *w = s_watches; w != nullptr; w = w->next) {
    if (strcmp(w->name, file->name) == 0) {
      w->cb(key, key_len, new_hdr.last_modified, w->user_data);
    }
  }

  return 0;
}

static int prv_settings_file_set_internal(struct pbl_settings_file *file, const void *key,
                                          size_t key_len, const void *val, size_t val_len,
                                          time_t timestamp) {
  int ret = prv_set_record(file, key, key_len, val, val_len, timestamp);
  if (ret < 0) {
    prv_note_rewrite_error(file, ret);
  }
  return ret;
}

int pbl_settings_set(struct pbl_settings_file *file, const void *key, size_t key_len,
                     const void *val, size_t val_len) {
  return prv_settings_file_set_internal(file, key, key_len, val, val_len, utc_time());
}

int pbl_settings_set_with_timestamp(struct pbl_settings_file *file, const void *key, size_t key_len,
                                    const void *val, size_t val_len, time_t timestamp) {
  return prv_settings_file_set_internal(file, key, key_len, val, val_len, timestamp);
}

int pbl_settings_mark_synced(struct pbl_settings_file *file, const void *key, size_t key_len) {
  // Cannot set keys while iterating (Try pbl_settings_rewrite)
  PBL_ASSERTN(file->cur_record_pos == 0);
  if (key_len > PBL_SETTINGS_KEY_MAX_LEN) {
    return -ERANGE;
  }

  // Find an existing record, if any, and mark it as synced
  int ret = prv_find(file, key, key_len);
  if (ret < 0) {
    return ret;
  }
  if (ret == 0) {
    return -ENOENT;
  }

  set_flag(&file->iter.hdr, SETTINGS_FLAG_SYNCED);
  return pbl_settings__raw_iter_write_header(&file->iter, &file->iter.hdr);
}

static void prv_mark_all_dirty_rewrite_cb(struct pbl_settings_file *old_file,
                                          struct pbl_settings_file *new_file,
                                          struct pbl_settings_record *info, void *context) {
  // Read key and value from old file
  uint8_t key[PBL_SETTINGS_KEY_MAX_LEN];
  pbl_settings_read_key(old_file, key, info->key_len);

  uint8_t *val = pbl_malloc(info->val_len);
  if (!val) {
    prv_note_rewrite_error(new_file, -ENOMEM);
    return;
  }
  pbl_settings_read_val(old_file, val, info->val_len);

  // Write to new file with original timestamp - records are dirty by default (no SYNCED flag)
  // Preserving the timestamp ensures sync conflict resolution works correctly
  prv_settings_file_set_internal(new_file, key, info->key_len, val, info->val_len,
                                 info->last_modified);
  pbl_free(val);
}

int pbl_settings_mark_all_dirty(struct pbl_settings_file *file) {
  return pbl_settings_rewrite(file, prv_mark_all_dirty_rewrite_cb, nullptr);
}

int pbl_settings_delete(struct pbl_settings_file *file, const void *key, size_t key_len) {
  return pbl_settings_set(file, key, key_len, nullptr, 0);
}

void pbl_settings_read_key(struct pbl_settings_file *file, void *key, size_t key_len) {
  int ret = pbl_settings__raw_iter_set_current_record_pos(&file->iter, file->cur_record_pos);
  if (ret < 0) {
    memset(key, 0, key_len);
    prv_note_rewrite_error(file, ret);
    return;
  }

  PBL_ASSERTN(key_len <= file->iter.hdr.key_len);
  ret = pbl_settings__raw_iter_read_key(&file->iter, key);
  if (ret < 0) {
    memset(key, 0, key_len);
    prv_note_rewrite_error(file, ret);
  }
}

void pbl_settings_read_val(struct pbl_settings_file *file, void *val, size_t val_len) {
  int ret = pbl_settings__raw_iter_set_current_record_pos(&file->iter, file->cur_record_pos);
  if (ret < 0) {
    memset(val, 0, val_len);
    prv_note_rewrite_error(file, ret);
    return;
  }

  PBL_ASSERTN(val_len <= file->iter.hdr.val_len);
  ret = pbl_settings__raw_iter_read_val(&file->iter, val, val_len);
  if (ret < 0) {
    memset(val, 0, val_len);
    prv_note_rewrite_error(file, ret);
  }
}

static int prv_each(struct pbl_settings_file *file, pbl_settings_each_cb_t cb, void *context) {
  // Cannot set keys while iterating
  PBL_ASSERTN(file->cur_record_pos == 0);
  struct pbl_settings_record info;
  int ret = prv_recover(file);
  if (ret < 0) {
    return ret;
  }

  for (ret = pbl_settings__raw_iter_begin(&file->iter);
       (ret == 0) && !pbl_settings__raw_iter_end(&file->iter);
       ret = pbl_settings__raw_iter_next(&file->iter)) {
    if (partially_written(&file->iter.hdr) || overwritten(&file->iter.hdr) ||
        deleted(&file->iter.hdr)) {
      continue;
    }
    info = (struct pbl_settings_record){
      .last_modified = file->iter.hdr.last_modified,
      .key_len = file->iter.hdr.key_len,
      .val_len = file->iter.hdr.val_len,
      .dirty = !flag_is_set(&file->iter.hdr, SETTINGS_FLAG_SYNCED),
    };
    file->cur_record_pos = pbl_settings__raw_iter_get_current_record_pos(&file->iter);
    // if the callback returns false, stop iterating.
    if (!cb(file, &info, context)) {
      break;
    }
    ret = pbl_settings__raw_iter_set_current_record_pos(&file->iter, file->cur_record_pos);
    if (ret < 0) {
      break;
    }
  }

  file->cur_record_pos = 0;
  return ret;
}

int pbl_settings_each(struct pbl_settings_file *file, pbl_settings_each_cb_t cb, void *context) {
  return prv_each(file, cb, context);
}

typedef struct {
  pbl_settings_rewrite_cb_t cb;
  struct pbl_settings_file *new_file;
  void *user_context;
} RewriteCbContext;
static bool prv_rewrite_cb(struct pbl_settings_file *file, struct pbl_settings_record *info,
                           void *context) {
  RewriteCbContext *cb_ctx = (RewriteCbContext *)context;
  cb_ctx->cb(file, cb_ctx->new_file, info, cb_ctx->user_context);
  return true; // continue iterating
}
int pbl_settings_rewrite(struct pbl_settings_file *file, pbl_settings_rewrite_cb_t cb,
                         void *context) {
  int ret = prv_recover(file);
  if (ret < 0) {
    return ret;
  }

  // The callback writes either the record times or the current time
  struct prv_live_records live;
  ret = prv_scan_live_records(file, &live);
  if (ret < 0) {
    return ret;
  }
  const uint16_t old_version = file->iter.file_hdr.version;
  uint16_t version = (live.time32 && pbl_settings__time_fits_time32(utc_time()))
                         ? SETTINGS_FILE_VERSION_TIME32
                         : SETTINGS_FILE_VERSION;
  int alloc = file->alloc_used_space;
  if (version > old_version) {
    alloc = prv_alloc_for(file, prv_used_space_at(file, &live, version));
    if (alloc < 0) {
      // No room for wider headers, but the records still fit version 1
      version = old_version;
      alloc = file->alloc_used_space;
    }
  }
  struct pbl_settings_file new_file;
  ret = prv_open_replacement(&new_file, file, version, alloc);
  if (ret < 0) {
    PBL_LOG_ERR("Could not open the file to rewrite %s into: %d", file->name, ret);
    return ret;
  }

  RewriteCbContext cb_ctx = (RewriteCbContext){
    .cb = cb,
    .new_file = &new_file,
    .user_context = context,
  };
  file->rewrite_error = 0;
  ret = prv_each(file, prv_rewrite_cb, &cb_ctx);
  if (ret == 0) {
    ret = (file->rewrite_error != 0) ? file->rewrite_error : new_file.rewrite_error;
  }
  if ((ret == 0) && new_file.needs_recovery) {
    ret = -EIO;
  }
  if (ret < 0) {
    PBL_LOG_ERR("Could not rewrite settings file %s: %d", file->name, ret);
    pbl_fs_discard(&new_file.iter.file);
    return ret;
  }

  return prv_commit(file, &new_file);
}
