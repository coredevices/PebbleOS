/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/logging/logging.h>

#include <pebble/applib/app_malloc.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/services/process_management/app_order_storage.h>

PBL_LOG_MODULE_DEFINE(service_process_management, CONFIG_SERVICE_PROCESS_MANAGEMENT_LOG_LEVEL);

#define ORDER_FILE "/lnc_ord"

typedef struct {
  struct pbl_mutex order_mutex;
  bool file_known_missing;
} AppOrderData;

static AppOrderData s_data;

void app_order_storage_init(void) {
  pbl_mutex_init(&s_data.order_mutex);
}

#if UNITTEST
void app_order_storage_reset_for_tests(void) {
  s_data.file_known_missing = false;
}
#endif

//! Must be called from the App Task
AppMenuOrderStorage *app_order_read_order(void) {
  PBL_ASSERT_TASK(PebbleTask_App);

  AppMenuOrderStorage *storage = nullptr;
  bool delete_file = false;
  pbl_mutex_lock(&s_data.order_mutex, PBL_FOREVER);

  // Early exit if we already know the file doesn't exist
  if (s_data.file_known_missing) {
    pbl_mutex_unlock(&s_data.order_mutex);
    return nullptr;
  }

  struct pbl_fs_file file;
  if (pbl_fs_open(&file, ORDER_FILE, PBL_FS_O_READ) < 0) {
    PBL_LOG_DBG("App menu order file does not exist");
    s_data.file_known_missing = true;
    pbl_mutex_unlock(&s_data.order_mutex);
    return nullptr;
  }

  // Check if it is an valid file
  if ((pbl_fs_size(&file) % sizeof(AppInstallId)) != sizeof(uint8_t)) {
    PBL_LOG_ERR("Invalid order storage file");
    delete_file = true;
    goto cleanup;
  }

  // Read the number of AppInstallId's listed in the file
  uint8_t list_length;
  if (pbl_fs_read(&file, &list_length, sizeof(uint8_t)) != sizeof(uint8_t)) {
    PBL_LOG_ERR("Could not read app menu order file");
    delete_file = true;
    goto cleanup;
  }

  // Allocate room for the order list array. Free'd by the caller of the function.
  storage = app_malloc(sizeof(AppMenuOrderStorage) + list_length * sizeof(AppInstallId));
  if (!storage) {
    PBL_LOG_ERR("Failed to malloc stored order install_id list");
    goto cleanup;
  }

  // read in entire list into array
  const int read_size = list_length * sizeof(AppInstallId);
  int rd_sz;
  if ((rd_sz = pbl_fs_read(&file, (uint8_t *)storage->id_list, read_size)) != read_size) {
    PBL_LOG_ERR("Corrupted ordered install_id list (Rd %d of %d bytes)", rd_sz, read_size);
    app_free(storage);
    storage = nullptr;
    delete_file = true;
    goto cleanup;
  }

  // set the list length
  storage->list_length = list_length;

cleanup:
  pbl_fs_close(&file);
  if (delete_file) {
    pbl_fs_unlink(ORDER_FILE);
  }

  pbl_mutex_unlock(&s_data.order_mutex);
  return storage;
}

//! Should be called on background work queue.
static void prv_app_order_write_order(AppMenuOrderStorage *storage) {
  pbl_mutex_lock(&s_data.order_mutex, PBL_FOREVER);

  int storage_size = sizeof(AppMenuOrderStorage) + (storage->list_length * sizeof(AppInstallId));

  struct pbl_fs_file file;
  int ret = pbl_fs_open(&file, ORDER_FILE, PBL_FS_O_REPLACE | PBL_FS_O_CREATE);
  if (ret == 0) {
    ret = pbl_fs_truncate(&file, storage_size);
    if (ret < 0) {
      pbl_fs_close(&file);
    }
  }

  if (ret < 0) {
    PBL_LOG_ERR("Could not create app menu order file");
    goto cleanup;
  }

  // write back the whole file
  int wrote_storage_bytes = pbl_fs_write(&file, (uint8_t *)storage, storage_size);

  if (wrote_storage_bytes != storage_size) {
    PBL_LOG_ERR("Failed to write all bytes of order list");
  }

  pbl_fs_close(&file);

  // File now exists, clear the missing flag
  s_data.file_known_missing = false;

cleanup:
  pbl_free(storage);
  pbl_mutex_unlock(&s_data.order_mutex);
}

typedef struct {
  const Uuid *uuid_list;
  uint8_t count;
  AppMenuOrderStorage *storage;
} UuidTranslateData;

// search for a UUID in a list of UUID's. Return the index in which it was found or -1 if not found.
int prv_uuid_search(const Uuid *find_me, const Uuid *uuid_list, uint8_t count) {
  for (int i = 0; i < count; i++) {
    if (uuid_equal(&uuid_list[i], find_me)) {
      return i;
    }
  }

  return -1;
}

// if an entry appears in the UUID list, place it's install_id in the correct index of
// storage->id_list
bool prv_enumerate_apps(AppInstallEntry *entry, void *data) {
  UuidTranslateData *my_data = (UuidTranslateData *)data;

  int idx = prv_uuid_search(&entry->uuid, my_data->uuid_list, my_data->count);

  if (idx < 0) {
    return true; // continue iterating
  }

  my_data->storage->id_list[idx] = entry->install_id;
  return true; // continue iterating
}

//! Should be called on background work queue.
void write_uuid_list_to_file(const Uuid *uuid_list, uint8_t count) {
  PBL_ASSERT_TASK(PebbleTask_SysWorkq);

  int storage_size = sizeof(AppMenuOrderStorage) + (count * sizeof(AppInstallId));
  AppMenuOrderStorage *storage = pbl_malloc(storage_size);
  memset(storage, 0, storage_size);

  UuidTranslateData data = {
    .uuid_list = uuid_list,
    .count = count,
    .storage = storage,
  };

  // go through all install entries
  app_install_enumerate_entries(prv_enumerate_apps, &data);
  storage->list_length = count;

  prv_app_order_write_order(storage);
}
