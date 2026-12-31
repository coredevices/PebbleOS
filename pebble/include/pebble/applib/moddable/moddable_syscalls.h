/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbl/fs/fs.h>
#include <pbl/settings/settings.h>

//! @file moddable_syscalls.h
//!
//! What the XS engine needs from the kernel. The engine runs unprivileged, in the app's memory.
//!
//! The kernel owns the files and stores the app opens, which the app names by handle, and closes
//! those left open when the app exits. An app only reaches its own.
//!
//! Buffers and strings have to be in the app's RAM: constants in flash are rejected.

//! Directory of the app's files, in its app file directory.
#define MODDABLE_FILE_DIR "xs/"

//! Longest path of a file, relative to the directory of the app's files.
#define MODDABLE_FILE_PATH_MAX_LEN (PBL_FS_NAME_MAX - 10 - (sizeof(MODDABLE_FILE_DIR) - 1))

//! Longest name of a key-value store.
#define MODDABLE_STORE_NAME_MAX_LEN 64

//! Files and stores an app can have open at a time, together, localStorage included. The file
//! system has 8 file handles for the whole watch.
#define MODDABLE_MAX_OPEN 5

//! Longest message shown by sys_moddable_show_fatal_error().
#define MODDABLE_FATAL_ERROR_MAX_LEN 255

//! Opens a file of the app.
//! @param path Path relative to the directory of the app's files.
//! @param flags PBL_FS_O_READ, PBL_FS_O_WRITE, PBL_FS_O_CREATE and PBL_FS_O_REPLACE.
//! @return A handle, or a negative errno: -EMFILE with @ref MODDABLE_MAX_OPEN open.
int sys_moddable_file_open(const char *path, uint32_t flags);

//! Closes a file. A file opened with PBL_FS_O_REPLACE then replaces the current one.
int sys_moddable_file_close(int handle);

//! @return The number of bytes read, less than @p len at the end of the file, or a negative errno.
int sys_moddable_file_read(int handle, uint32_t offset, void *buf, size_t len);

//! @return The number of bytes written, or a negative errno.
int sys_moddable_file_write(int handle, uint32_t offset, const void *buf, size_t len);

//! @return The size of an open file, or a negative errno.
int sys_moddable_file_get_size(int handle);

//! Gives a file that was just created its size.
int sys_moddable_file_set_size(int handle, uint32_t size);

//! @return The size of the file at @p path, or a negative errno.
int sys_moddable_file_stat(const char *path);

//! @return @p min_size rounded up to what the file takes in flash, or a negative errno.
int sys_moddable_file_optimal_size(const char *path, uint32_t min_size);

//! Deletes a file.
//! @return 0, or a negative errno: -EBUSY if the file is open.
int sys_moddable_file_unlink(const char *path);

//! Starts listing the app's files, ending a listing in progress.
int sys_moddable_dir_open(void);

//! Gets the path of the next file, relative to the directory of the app's files.
//! @param[out] path Path, at least @ref MODDABLE_FILE_PATH_MAX_LEN + 1 bytes.
//! @return 1, 0 when there are no more files, or a negative errno.
int sys_moddable_dir_read(char *path, size_t size);

//! Ends the listing started by sys_moddable_dir_open().
void sys_moddable_dir_close(void);

//! Opens a key-value store of the app, creating it if needed.
//! @param name "<app UUID>-<name>", or "local-<app UUID>".
//! @return A handle, or a negative errno: -EBUSY if the store is open, -EACCES if it is not one of
//! the app's.
int sys_moddable_store_open(const char *name);

//! Closes a key-value store.
int sys_moddable_store_close(int handle);

//! @return The length of the value, 0 if there is none, or a negative errno.
int sys_moddable_store_get_len(int handle, const void *key, size_t key_len);

//! Gets the first @p val_len bytes of a value.
int sys_moddable_store_get(int handle, const void *key, size_t key_len, void *val, size_t val_len);

//! Sets a value.
int sys_moddable_store_set(int handle, const void *key, size_t key_len, const void *val,
                           size_t val_len);

//! Deletes a value.
int sys_moddable_store_delete(int handle, const void *key, size_t key_len);

//! Gets the keys of a store, each as a length byte followed by the key.
//! @param[out] buf Buffer. Keys that do not fit are left out.
//! @return The number of bytes all the keys take, or a negative errno.
int sys_moddable_store_get_keys(int handle, uint8_t *buf, size_t size);

//! Connects the app to xsbug over the phone. Only while the phone listens to app logs.
//! @return Whether it is connected.
bool sys_moddable_debug_connect(void);

//! Ends the debugging session, dropping what was not read.
void sys_moddable_debug_disconnect(void);

//! @return Whether there is something to read from xsbug.
bool sys_moddable_debug_is_readable(void);

//! Reads from xsbug. Waits a moment if there is nothing to read.
//! @return The number of bytes read, or -ENOTCONN once the session is over.
int sys_moddable_debug_receive(void *buf, size_t size);

//! Sends to xsbug.
//! @param more Whether more of the same message follows.
//! @return 0, or -ENOTCONN.
int sys_moddable_debug_send(const void *buf, size_t len, bool more);

//! @return Whether the phone listens to app logs.
bool sys_moddable_is_log_enabled(void);

//! Gets the name of the app, truncated to @p size.
void sys_moddable_get_app_name(char *name, size_t size);

//! Gets the serial number of the watch, truncated to @p size.
void sys_moddable_get_serial_number(char *serial, size_t size);

//! Shows an error over whatever runs once the app is gone. A watchface is replaced by the default
//! one: the caller has to keep running until then.
void sys_moddable_show_fatal_error(const char *message);
