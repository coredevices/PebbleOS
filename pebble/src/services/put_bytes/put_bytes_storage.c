/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>

#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

#include <pebble/services/put_bytes/put_bytes_storage_internal.h>

PBL_LOG_MODULE_DECLARE(service_put_bytes, CONFIG_SERVICE_PUT_BYTES_LOG_LEVEL);

#ifdef UNITTEST
extern const PutBytesStorageImplementation s_raw_implementation;
extern const PutBytesStorageImplementation s_file_implementation;
#else // #ifdef UNITTEST
#include <pebble/services/put_bytes/put_bytes_storage_raw.h>

static const PutBytesStorageImplementation s_raw_implementation = {
  .init = pb_storage_raw_init,
  .get_max_size = pb_storage_raw_get_max_size,
  .write = pb_storage_raw_write,
  .calculate_crc = pb_storage_raw_calculate_crc,
  .deinit = pb_storage_raw_deinit
};

#ifdef CONFIG_FS
#include <pebble/services/put_bytes/put_bytes_storage_file.h>

static const PutBytesStorageImplementation s_file_implementation = {
  .init = pb_storage_file_init,
  .get_max_size = pb_storage_file_get_max_size,
  .write = pb_storage_file_write,
  .calculate_crc = pb_storage_file_calculate_crc,
  .deinit = pb_storage_file_deinit
};
#endif // CONFIG_FS
#endif // #ifdef UNITTEST

int pb_storage_write(PutBytesStorage *storage, uint32_t offset, const uint8_t *buffer,
                     uint32_t length) {
  return storage->impl->write(storage, offset, buffer, length);
}

int pb_storage_append(PutBytesStorage *storage, const uint8_t *buffer, uint32_t length) {
  int ret = pb_storage_write(storage, storage->current_offset, buffer, length);
  if (ret < 0) {
    return ret;
  }

  storage->current_offset += length;

  return 0;
}

int pb_storage_calculate_crc(PutBytesStorage *storage, PutBytesCrcType crc_type, uint32_t *crc) {
  return storage->impl->calculate_crc(storage, crc_type, crc);
}

bool pb_storage_init(PutBytesStorage *storage, PutBytesObjectType object_type, uint32_t total_size,
                     PutBytesStorageInfo *info, uint32_t append_offset) {
  static const PutBytesStorageImplementation *IMPL_FOR_OBJECT_TYPE[] = {
    [ObjectFirmware] = &s_raw_implementation,
    [ObjectRecovery] = &s_raw_implementation,
    [ObjectSysResources] = &s_raw_implementation,
#ifdef CONFIG_FS
    [ObjectAppResources] = &s_file_implementation,
    [ObjectWatchApp] = &s_file_implementation,
    [ObjectFile] = &s_file_implementation,
    [ObjectWatchWorker] = &s_file_implementation
#endif
  };

  // Make sure we haven't initialized this storage yet.
  PBL_ASSERTN(info && storage && storage->impl == nullptr);

  if (object_type >= PBL_ARRAY_SIZE(IMPL_FOR_OBJECT_TYPE) ||
      IMPL_FOR_OBJECT_TYPE[object_type] == nullptr) {
    PBL_LOG_WRN("Unsupported PutBytesObjectType %u", object_type);
    return false;
  }

  const PutBytesStorageImplementation *impl = IMPL_FOR_OBJECT_TYPE[object_type];

  uint32_t max_size = impl->get_max_size(object_type);
  if (total_size > max_size) {
    PBL_LOG_WRN("Invalid size for type %u, size: %" PRIu32 ", max_size: %" PRIu32, object_type,
                total_size, max_size);
    return false;
  }

  storage->impl = impl;
  return storage->impl->init(storage, object_type, total_size, info, append_offset);
}

void pb_storage_deinit(PutBytesStorage *storage, bool is_success) {
  if (storage->impl) {
    storage->impl->deinit(storage, is_success);
    *storage = (PutBytesStorage){};
  }
}

extern bool pb_storage_raw_get_status(PutBytesObjectType obj_type, PbInstallStatus *status);
bool pb_storage_get_status(PutBytesObjectType obj_type, PbInstallStatus *status) {
  switch (obj_type) {
    case ObjectFirmware:
    case ObjectRecovery:
    case ObjectSysResources:
      return pb_storage_raw_get_status(obj_type, status);
    default: // Partial installs not supported for othe object types today
      return false;
  }
}
