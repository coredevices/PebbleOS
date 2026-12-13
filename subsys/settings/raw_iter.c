/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "raw_iter.h"

#include <errno.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>

PBL_LOG_MODULE_DECLARE(settings, CONFIG_SETTINGS_LOG_LEVEL);

#if UNITTEST
static uint32_t s_num_record_changes;
#endif

static int sfs_seek(struct pbl_settings_raw_iter *iter, int pos) {
  int status = pbl_fs_seek(&iter->file, pos, PBL_FS_SEEK_SET);
  if (status < 0) {
    PBL_LOG_ERR("Could not seek %s to %d: %d", iter->file_name, pos, status);
    return status;
  }

  return 0;
}

static int sfs_read(struct pbl_settings_raw_iter *iter, void *data, int data_len) {
  if (data_len == 0) {
    return 0;
  }

  int status = pbl_fs_read(&iter->file, data, data_len);
  if (status < 0) {
    PBL_LOG_ERR("Could not read %d bytes of %s: %d", data_len, iter->file_name, status);
    return status;
  }
  if (status != data_len) {
    PBL_LOG_ERR("Short read of %s: %d of %d bytes", iter->file_name, status, data_len);
    return -EBADMSG;
  }

  return 0;
}

static int sfs_write(struct pbl_settings_raw_iter *iter, const void *data, int data_len) {
  if (data_len == 0) {
    return 0;
  }

  int status = pbl_fs_write(&iter->file, data, data_len);
  if (status < 0) {
    PBL_LOG_ERR("Could not write %d bytes of %s: %d", data_len, iter->file_name, status);
    return status;
  }
  if (status != data_len) {
    PBL_LOG_ERR("Short write of %s: %d of %d bytes", iter->file_name, status, data_len);
    return -EIO;
  }

  return 0;
}

static int sfs_pread(struct pbl_settings_raw_iter *iter, int pos, void *data, int data_len) {
  int size = pbl_fs_size(&iter->file);
  if (size < 0) {
    PBL_LOG_ERR("Could not get the size of %s: %d", iter->file_name, size);
    return size;
  }
  if ((pos < 0) || (pos + data_len > size)) {
    PBL_LOG_ERR("Read of %s past its end: %d bytes at %d", iter->file_name, data_len, pos);
    return -EBADMSG;
  }

  int ret = sfs_seek(iter, pos);
  if (ret < 0) {
    return ret;
  }

  return sfs_read(iter, data, data_len);
}

static int sfs_pwrite(struct pbl_settings_raw_iter *iter, int pos, const void *data, int data_len) {
  int ret = sfs_seek(iter, pos);
  if (ret < 0) {
    return ret;
  }

  return sfs_write(iter, data, data_len);
}

// Leaves no current record on failure, see pbl_settings__raw_iter_get_current_record_pos().
static int prv_read_hdr(struct pbl_settings_raw_iter *iter, int pos) {
  iter->hdr_pos = pos;
  int ret = sfs_pread(iter, pos, &iter->hdr, sizeof(iter->hdr));
  if (ret < 0) {
    iter->hdr_pos = -1;
  }

  return ret;
}

static int prv_key_pos(struct pbl_settings_raw_iter *iter) {
  return iter->hdr_pos + sizeof(struct pbl_settings_record_hdr);
}

static int prv_val_pos(struct pbl_settings_raw_iter *iter) {
  return prv_key_pos(iter) + iter->hdr.key_len;
}

///////////////////////////
// Actual Iteration Code //
///////////////////////////

int pbl_settings__raw_iter_init(struct pbl_settings_raw_iter *iter, struct pbl_fs_file *file,
                                const char *file_name) {
  *iter = (struct pbl_settings_raw_iter){};
  iter->file = *file;
  iter->file_name = file_name;
  iter->hdr_pos = -1;
  iter->resumed_pos = -1;

  return sfs_pread(iter, 0, &iter->file_hdr, sizeof(iter->file_hdr));
}

int pbl_settings__raw_iter_write_file_header(struct pbl_settings_raw_iter *iter,
                                             struct pbl_settings_file_hdr *file_hdr) {
  int ret = sfs_pwrite(iter, 0, file_hdr, sizeof(*file_hdr));
  if (ret < 0) {
    return ret;
  }

  iter->file_hdr = *file_hdr;
  iter->hdr_pos = -1;
  iter->resumed_pos = -1;
  return 0;
}

int pbl_settings__raw_iter_begin(struct pbl_settings_raw_iter *iter) {
  iter->resumed_pos = sizeof(iter->file_hdr);
  return prv_read_hdr(iter, sizeof(iter->file_hdr));
}

void pbl_settings__raw_iter_resume(struct pbl_settings_raw_iter *iter) {
  iter->resumed_pos = iter->hdr_pos;
}

int pbl_settings__raw_iter_next(struct pbl_settings_raw_iter *iter) {
#if UNITTEST
  s_num_record_changes++;
#endif

  return prv_read_hdr(iter,
                      iter->hdr_pos + sizeof(iter->hdr) + iter->hdr.key_len + iter->hdr.val_len);
}

bool pbl_settings__raw_iter_end(struct pbl_settings_raw_iter *iter) {
  struct pbl_settings_record_hdr *hdr = &iter->hdr;
  return (hdr->last_modified == 0xffffffff) &&
         (hdr->flags == ((1 << FLAGS_BITS) - 1) && (hdr->key_hash == 0xff) &&
          (hdr->key_len == ((1 << KEY_LEN_BITS) - 1)) && (hdr->val_len == SETTINGS_EOF_MARKER));
}

int pbl_settings__raw_iter_get_current_record_pos(struct pbl_settings_raw_iter *iter) {
  return iter->hdr_pos;
}

int pbl_settings__raw_iter_get_resumed_record_pos(struct pbl_settings_raw_iter *iter) {
  return iter->resumed_pos;
}

int pbl_settings__raw_iter_set_current_record_pos(struct pbl_settings_raw_iter *iter, int pos) {
  return prv_read_hdr(iter, pos);
}

int pbl_settings__raw_iter_read_key(struct pbl_settings_raw_iter *iter, uint8_t *key_out) {
  if (iter->hdr.key_len == 0) {
    return 0;
  }

  return sfs_pread(iter, prv_key_pos(iter), key_out, iter->hdr.key_len);
}

int pbl_settings__raw_iter_read_val(struct pbl_settings_raw_iter *iter, uint8_t *val_out,
                                    int val_len) {
  if (iter->hdr.val_len == 0) {
    return 0;
  }

  return sfs_pread(iter, prv_val_pos(iter), val_out, val_len);
}

int pbl_settings__raw_iter_read_key_val(struct pbl_settings_raw_iter *iter, uint8_t *key_val_out) {
  const int kv_len = iter->hdr.key_len + iter->hdr.val_len;
  if (kv_len == 0) {
    return 0;
  }

  return sfs_pread(iter, prv_key_pos(iter), key_val_out, kv_len);
}

int pbl_settings__raw_iter_write_header(struct pbl_settings_raw_iter *iter,
                                        struct pbl_settings_record_hdr *hdr) {
  PBL_ASSERTN(hdr->key_len <= PBL_SETTINGS_KEY_MAX_LEN);
  PBL_ASSERTN(hdr->val_len <= PBL_SETTINGS_VAL_MAX_LEN);

  int ret = sfs_pwrite(iter, iter->hdr_pos, hdr, sizeof(*hdr));
  if (ret < 0) {
    return ret;
  }

  iter->hdr = *hdr;
  return 0;
}

int pbl_settings__raw_iter_write_key(struct pbl_settings_raw_iter *iter, const uint8_t *key) {
  if (iter->hdr.key_len == 0) {
    return 0;
  }

  return sfs_pwrite(iter, prv_key_pos(iter), key, iter->hdr.key_len);
}

int pbl_settings__raw_iter_write_val(struct pbl_settings_raw_iter *iter, const uint8_t *val) {
  if (iter->hdr.val_len == 0) {
    return 0;
  }

  return sfs_pwrite(iter, prv_val_pos(iter), val, iter->hdr.val_len);
}

int pbl_settings__raw_iter_write_key_val(struct pbl_settings_raw_iter *iter,
                                         const uint8_t *key_val) {
  const int kv_len = iter->hdr.key_len + iter->hdr.val_len;
  if (kv_len == 0) {
    return 0;
  }

  return sfs_pwrite(iter, prv_key_pos(iter), key_val, kv_len);
}

int pbl_settings__raw_iter_write_byte(struct pbl_settings_raw_iter *iter, int offset,
                                      uint8_t byte) {
  return sfs_pwrite(iter, prv_val_pos(iter) + offset, &byte, 1);
}

void pbl_settings__raw_iter_deinit(struct pbl_settings_raw_iter *iter) {
  int status = pbl_fs_close(&iter->file);
  if (status < 0) {
    PBL_LOG_WRN("Could not close settings file");
  }
}

#if UNITTEST
uint32_t pbl_settings__raw_iter_get_num_record_searches(void) {
  return s_num_record_changes;
}
#endif
