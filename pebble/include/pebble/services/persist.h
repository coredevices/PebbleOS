/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/util/uuid.h>

/**
 * @defgroup services_persist Persist
 * @ingroup services
 * @brief Per-app persistent key-value stores.
 *
 * A store is a struct pbl_settings_file named after the app UUID. An app and its worker share one
 * store, file handle and struct pbl_settings_file state. The file is created lazily on first
 * access.
 *
 * The struct pbl_settings_file is not reentrant: access it only between
 * persist_service_lock_and_get_store() and persist_service_unlock_store().
 *
 * @code{.c}
 * struct pbl_settings_file *file = persist_service_lock_and_get_store(&app_uuid);
 * if (file == NULL) {
 *   return -EIO;
 * }
 * int rv = pbl_settings_set(file, &key, sizeof(key), &value, sizeof(value));
 * persist_service_unlock_store(file);
 * @endcode
 * @{
 */

/** @brief Settings file backing a store. */
struct pbl_settings_file;

/**
 * @brief Initialize the persist service.
 *
 * Called once at boot. Migrates and cleans up files in legacy naming schemes.
 */
void persist_service_init(void);

/**
 * @brief Get the per-app storage capacity.
 *
 * @return Capacity in bytes.
 */
size_t persist_service_get_max_size(void);

/**
 * @brief Lock the persist service and get the store of an app.
 *
 * Opens or creates the file on first use. The app must have been opened with
 * persist_service_client_open(). The lock is held until persist_service_unlock_store().
 *
 * @param uuid App UUID.
 * @return Store of the app, or NULL if its file cannot be opened; the lock is then not held.
 */
struct pbl_settings_file *persist_service_lock_and_get_store(const Uuid *uuid);

/**
 * @brief Unlock a store obtained with persist_service_lock_and_get_store().
 *
 * @param store Store to unlock.
 */
void persist_service_unlock_store(struct pbl_settings_file *store);

/**
 * @brief Check whether a key of a store holds a value.
 *
 * @param uuid App UUID.
 * @param key Key.
 * @return true if the key holds a value, false also if the store cannot be opened.
 */
bool persist_service_exists(const Uuid *uuid, uint32_t key);

/**
 * @brief Get the length of a value of a store.
 *
 * @param uuid App UUID.
 * @param key Key.
 * @return Value length in bytes.
 * @retval -ENOENT No such value.
 * @retval -EIO The store cannot be opened.
 */
int persist_service_get_len(const Uuid *uuid, uint32_t key);

/**
 * @brief Read the first bytes of a value of a store.
 *
 * Same as pbl_settings_get() on the store.
 *
 * @param uuid App UUID.
 * @param key Key.
 * @param[out] val Value buffer.
 * @param len Bytes to read, at most the stored value length.
 * @retval 0 Value read.
 * @retval -EIO The store cannot be opened.
 * @return Other negative errno values from pbl_settings_get().
 */
int persist_service_get(const Uuid *uuid, uint32_t key, void *val, size_t len);

/**
 * @brief Read a value of a store, truncated to a buffer.
 *
 * @param uuid App UUID.
 * @param key Key.
 * @param[out] buf Buffer.
 * @param size Size of @p buf.
 * @return Bytes read.
 * @retval -ENOENT No such value.
 * @retval -EIO The store cannot be opened.
 * @return Other negative errno values from pbl_settings_get().
 */
int persist_service_read(const Uuid *uuid, uint32_t key, void *buf, size_t size);

/**
 * @brief Write a value of a store.
 *
 * @param uuid App UUID.
 * @param key Key.
 * @param val Value.
 * @param len Length of @p val in bytes.
 * @retval 0 Value written.
 * @retval -EIO The store cannot be opened.
 * @return Other negative errno values from pbl_settings_set().
 */
int persist_service_set(const Uuid *uuid, uint32_t key, const void *val, size_t len);

/**
 * @brief Delete a value of a store.
 *
 * @param uuid App UUID.
 * @param key Key.
 * @retval 0 Value deleted.
 * @retval -ENOENT No such value.
 * @retval -EIO The store cannot be opened.
 * @return Other negative errno values from pbl_settings_delete().
 */
int persist_service_delete(const Uuid *uuid, uint32_t key);

/**
 * @brief Register a process using the store of an app.
 *
 * Called during process startup.
 *
 * @param uuid App UUID.
 */
void persist_service_client_open(const Uuid *uuid);

/**
 * @brief Unregister a process using the store of an app.
 *
 * Called after the process exits. The store is closed and released when its last user leaves.
 *
 * @param uuid App UUID.
 */
void persist_service_client_close(const Uuid *uuid);

/**
 * @brief Delete the persist file of an app.
 *
 * @param uuid App UUID.
 * @retval 0 File removed.
 * @return Negative errno from the file system on failure.
 */
int persist_service_delete_file(const Uuid *uuid);

/** @} */
