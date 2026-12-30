/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <pebble/applib/moddable/moddable_private.h>
#include <pebble/applib/moddable/moddable_syscalls.h>

#ifdef CONFIG_MODDABLE_XS

#include <pbl/fs/pfs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/thread.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/protocol.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/task_wdt/task_wdt.h>
#include <pbl/util/math.h>
#include <pbl/util/string.h>

#include <pebble/applib/app_logging.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/mfg_info.h>
#include <pebble/services/process_management/app_file.h>
#include <pebble/shell/normal/watchface.h>
#include <pebble/ui/dialogs/expandable_dialog.h>
#include <pebble/ui/modals/modal_manager.h>
#include <resource/resource_ids.auto.h>

#define APP_DIR_LEN (APP_FILE_NAME_PREFIX_LENGTH + sizeof(MODDABLE_FILE_DIR) - 1)
static_assert(MODDABLE_FILE_PATH_MAX_LEN + APP_DIR_LEN == PBL_FS_NAME_MAX);

//! Far above what the flash holds, and far below what overflows the file system's arithmetic.
#define FILE_SIZE_MAX (64 * 1024 * 1024)

#define FILE_FLAGS (PBL_FS_O_READ | PBL_FS_O_WRITE | PBL_FS_O_CREATE | PBL_FS_O_REPLACE)

#define STORE_SIZE 8192

//! Bytes from xsbug the kernel holds for the app.
#define DEBUG_QUEUE_MAX_SIZE (8 * 1024)

//! Something the app has open. Only the App task touches these, and Main once it is gone.
typedef struct {
  bool is_store;
  union {
    struct pbl_fs_file file;
    struct pbl_settings_file store;
  };
  //! Name of a store, empty for a file.
  char name[];
} OpenItem;

typedef struct DebugFragment {
  struct DebugFragment *next;
  size_t length;
  size_t offset;
  uint8_t bytes[];
} DebugFragment;

static OpenItem *s_open[MODDABLE_MAX_OPEN];

static struct pbl_fs_dir s_dir;
static bool s_dir_is_open;

//! Protects the debugger state, shared with the task that receives from the phone.
static PBL_MUTEX_DEFINE(s_debug_lock);
static bool s_debug_connected;
static DebugFragment *s_debug_fragments;
static size_t s_debug_queued;
//! Message being sent, only touched like s_open.
static struct pbl_pp_send_buffer *s_debug_send;
static size_t s_debug_send_room;

//! These are for the engine of the running app, though any app can jump to them.
static void prv_check_caller(bool from_user) {
  if (!from_user) {
    return;
  }
  const PebbleProcessMd *md = app_manager_get_current_app_md();
  if (pebble_task_get_current() != PebbleTask_App || md == nullptr || !md->is_moddable_app) {
    pbl_syscall_fail();
  }
}

// Files and stores
////////////////////////////////////////////////////////////////////////////////////////////////////

static int prv_find_free(void) {
  for (int i = 0; i < MODDABLE_MAX_OPEN; i++) {
    if (s_open[i] == nullptr) {
      return i;
    }
  }
  return -EMFILE;
}

static OpenItem *prv_get(int handle, bool is_store) {
  if (handle < 1 || handle > MODDABLE_MAX_OPEN) {
    return nullptr;
  }
  OpenItem *item = s_open[handle - 1];
  return (item != nullptr && item->is_store == is_store) ? item : nullptr;
}

static struct pbl_fs_file *prv_get_file(int handle) {
  OpenItem *item = prv_get(handle, false);
  return (item != nullptr) ? &item->file : nullptr;
}

static struct pbl_settings_file *prv_get_store(int handle) {
  OpenItem *item = prv_get(handle, true);
  return (item != nullptr) ? &item->store : nullptr;
}

static void prv_release(int handle) {
  pbl_free(s_open[handle - 1]);
  s_open[handle - 1] = nullptr;
}

//! Whether a path stays below the directory it is relative to, on any file system.
static bool prv_is_path_contained(const char *path) {
  if (path[0] == '/') {
    return false;
  }
  while (true) {
    const size_t len = strcspn(path, "/");
    if ((len == 1 && path[0] == '.') || (len == 2 && path[0] == '.' && path[1] == '.')) {
      return false;
    }
    if (path[len] == '\0') {
      return true;
    }
    path += len + 1;
  }
}

//! Makes the absolute path of a file of the app.
//! @return The path, to be freed, or nullptr with the reason in @p err.
static char *prv_make_path(const char *path, int *err) {
  const size_t len = strnlen(path, MODDABLE_FILE_PATH_MAX_LEN + 1);
  if (len > MODDABLE_FILE_PATH_MAX_LEN) {
    *err = -ENAMETOOLONG;
    return nullptr;
  }

  // Too big for the syscall stack
  const size_t dir_len = strlen(APP_FILE_DIR) + APP_DIR_LEN;
  const size_t size = dir_len + len + 1;
  char *full_path = pbl_malloc(size);
  if (full_path == nullptr) {
    *err = -ENOMEM;
    return nullptr;
  }
  app_file_path_make(full_path, size, app_manager_get_current_app_id(), MODDABLE_FILE_DIR,
                     sizeof(MODDABLE_FILE_DIR) - 1);
  memcpy(&full_path[dir_len], path, len);
  full_path[dir_len + len] = '\0';

  // Check the copy: that is the one in use
  if (len == 0 || !prv_is_path_contained(&full_path[dir_len])) {
    pbl_free(full_path);
    *err = -EINVAL;
    return nullptr;
  }
  return full_path;
}

PBL_SYSCALL(int, sys_moddable_file_open, (STRN, const char *, path, MODDABLE_FILE_PATH_MAX_LEN),
            (VAL, uint32_t, flags)) {
  prv_check_caller(from_user);

  if ((flags & ~FILE_FLAGS) != 0) {
    return -EINVAL;
  }
  const int index = prv_find_free();
  if (index < 0) {
    return index;
  }

  int ret = 0;
  char *full_path = prv_make_path(path, &ret);
  if (full_path == nullptr) {
    return ret;
  }
  OpenItem *item = pbl_zalloc(sizeof(*item));
  ret = (item != nullptr) ? pbl_fs_open(&item->file, full_path, flags) : -ENOMEM;
  pbl_free(full_path);
  if (ret < 0) {
    pbl_free(item);
    return ret;
  }

  s_open[index] = item;
  return index + 1;
}

PBL_SYSCALL(int, sys_moddable_file_close, (VAL, int, handle)) {
  prv_check_caller(from_user);

  struct pbl_fs_file *file = prv_get_file(handle);
  if (file == nullptr) {
    return -EBADF;
  }
  const int ret = pbl_fs_close(file);
  prv_release(handle);
  return ret;
}

static int prv_seek(struct pbl_fs_file *file, uint32_t offset) {
  if (offset > FILE_SIZE_MAX) {
    return -EINVAL;
  }
  const off_t ret = pbl_fs_seek(file, (off_t)offset, PBL_FS_SEEK_SET);
  return (ret < 0) ? (int)ret : 0;
}

PBL_SYSCALL(int, sys_moddable_file_read, (VAL, int, handle), (VAL, uint32_t, offset),
            (OUT_BUF, void *, buf, len), (VAL, size_t, len)) {
  prv_check_caller(from_user);

  struct pbl_fs_file *file = prv_get_file(handle);
  if (file == nullptr) {
    return -EBADF;
  }
  const int ret = prv_seek(file, offset);
  return (ret < 0) ? ret : (int)pbl_fs_read(file, buf, len);
}

PBL_SYSCALL(int, sys_moddable_file_write, (VAL, int, handle), (VAL, uint32_t, offset),
            (IN_BUF, const void *, buf, len), (VAL, size_t, len)) {
  prv_check_caller(from_user);

  struct pbl_fs_file *file = prv_get_file(handle);
  if (file == nullptr) {
    return -EBADF;
  }
  const int ret = prv_seek(file, offset);
  return (ret < 0) ? ret : (int)pbl_fs_write(file, buf, len);
}

PBL_SYSCALL(int, sys_moddable_file_get_size, (VAL, int, handle)) {
  prv_check_caller(from_user);

  struct pbl_fs_file *file = prv_get_file(handle);
  return (file == nullptr) ? -EBADF : (int)pbl_fs_size(file);
}

PBL_SYSCALL(int, sys_moddable_file_set_size, (VAL, int, handle), (VAL, uint32_t, size)) {
  prv_check_caller(from_user);

  struct pbl_fs_file *file = prv_get_file(handle);
  if (file == nullptr) {
    return -EBADF;
  }
  return (size > FILE_SIZE_MAX) ? -ENOSPC : pbl_fs_truncate(file, (off_t)size);
}

PBL_SYSCALL(int, sys_moddable_file_stat, (STRN, const char *, path, MODDABLE_FILE_PATH_MAX_LEN)) {
  prv_check_caller(from_user);

  int ret = 0;
  char *full_path = prv_make_path(path, &ret);
  if (full_path == nullptr) {
    return ret;
  }
  struct pbl_fs_dirent *entry = pbl_malloc(sizeof(*entry));
  ret = (entry != nullptr) ? pbl_fs_stat(full_path, entry) : -ENOMEM;
  if (ret == 0) {
    ret = (int)entry->size;
  }
  pbl_free(entry);
  pbl_free(full_path);
  return ret;
}

PBL_SYSCALL(int, sys_moddable_file_optimal_size,
            (STRN, const char *, path, MODDABLE_FILE_PATH_MAX_LEN), (VAL, uint32_t, min_size)) {
  prv_check_caller(from_user);

  if (min_size > FILE_SIZE_MAX) {
    return -ENOSPC;
  }
  int ret = 0;
  char *full_path = prv_make_path(path, &ret);
  if (full_path == nullptr) {
    return ret;
  }
  ret = pbl_fs_pfs_optimal_size(full_path, min_size);
  pbl_free(full_path);
  return ret;
}

PBL_SYSCALL(int, sys_moddable_file_unlink, (STRN, const char *, path, MODDABLE_FILE_PATH_MAX_LEN)) {
  prv_check_caller(from_user);

  int ret = 0;
  char *full_path = prv_make_path(path, &ret);
  if (full_path == nullptr) {
    return ret;
  }
  // Deleting an open file panics, so check first
  struct pbl_fs_file file;
  ret = pbl_fs_open(&file, full_path, PBL_FS_O_READ);
  if (ret == 0) {
    pbl_fs_close(&file);
    ret = pbl_fs_unlink(full_path);
  }
  pbl_free(full_path);
  return ret;
}

static void prv_dir_close(void) {
  if (s_dir_is_open) {
    pbl_fs_closedir(&s_dir);
    s_dir_is_open = false;
  }
}

PBL_SYSCALL(int, sys_moddable_dir_open) {
  prv_check_caller(from_user);

  prv_dir_close();
  const int ret = pbl_fs_opendir(&s_dir, APP_FILE_DIR);
  s_dir_is_open = (ret == 0);
  return ret;
}

PBL_SYSCALL(int, sys_moddable_dir_read, (OUT_BUF, char *, path, size), (VAL, size_t, size)) {
  prv_check_caller(from_user);

  if (!s_dir_is_open) {
    return -EBADF;
  }
  if (size < MODDABLE_FILE_PATH_MAX_LEN + 1) {
    return -EINVAL;
  }

  struct pbl_fs_dirent *entry = pbl_malloc(sizeof(*entry));
  if (entry == nullptr) {
    return -ENOMEM;
  }

  char dir[APP_DIR_LEN + 1];
  app_file_name_make(dir, sizeof(dir), app_manager_get_current_app_id(), MODDABLE_FILE_DIR,
                     sizeof(MODDABLE_FILE_DIR) - 1);

  // The directory lists every file of the watch: the app only learns of its own
  int ret;
  while ((ret = pbl_fs_readdir(&s_dir, entry)) == 0 && entry->name[0] != '\0') {
    if (strncmp(entry->name, dir, APP_DIR_LEN) == 0) {
      strncpy(path, &entry->name[APP_DIR_LEN], MODDABLE_FILE_PATH_MAX_LEN);
      path[MODDABLE_FILE_PATH_MAX_LEN] = '\0';
      ret = 1;
      break;
    }
  }
  pbl_free(entry);
  return ret;
}

PBL_SYSCALL(void, sys_moddable_dir_close) {
  prv_check_caller(from_user);
  prv_dir_close();
}

//! Whether a store is one of the app's, from the name it carries.
static bool prv_is_store_name_allowed(const char *name) {
  static const char LOCAL_PREFIX[] = "local-";

  char uuid[UUID_STRING_BUFFER_LENGTH];
  uuid_to_string(&app_manager_get_current_app_md()->uuid, uuid);
  const size_t uuid_len = strlen(uuid);

  if (strncmp(name, LOCAL_PREFIX, sizeof(LOCAL_PREFIX) - 1) == 0) {
    return strcmp(&name[sizeof(LOCAL_PREFIX) - 1], uuid) == 0;
  }
  return strncmp(name, uuid, uuid_len) == 0 && name[uuid_len] == '-' && prv_is_path_contained(name);
}

PBL_SYSCALL(int, sys_moddable_store_open, (STRN, const char *, name, MODDABLE_STORE_NAME_MAX_LEN)) {
  prv_check_caller(from_user);

  char path[sizeof(APP_FILE_DIR) + MODDABLE_STORE_NAME_MAX_LEN] = APP_FILE_DIR;
  char *copy = &path[sizeof(APP_FILE_DIR) - 1];
  strncpy(copy, name, MODDABLE_STORE_NAME_MAX_LEN);
  copy[MODDABLE_STORE_NAME_MAX_LEN] = '\0';
  if (!prv_is_store_name_allowed(copy)) {
    return -EACCES;
  }

  // Opening a settings file twice asserts
  for (int i = 0; i < MODDABLE_MAX_OPEN; i++) {
    if (s_open[i] != nullptr && s_open[i]->is_store && strcmp(s_open[i]->name, copy) == 0) {
      return -EBUSY;
    }
  }

  const int index = prv_find_free();
  if (index < 0) {
    return index;
  }
  OpenItem *item = pbl_zalloc(sizeof(*item) + strlen(copy) + 1);
  if (item == nullptr) {
    return -ENOMEM;
  }
  const int ret = pbl_settings_open(&item->store, path, STORE_SIZE);
  if (ret < 0) {
    pbl_free(item);
    return ret;
  }

  item->is_store = true;
  strcpy(item->name, copy);
  s_open[index] = item;
  return index + 1;
}

PBL_SYSCALL(int, sys_moddable_store_close, (VAL, int, handle)) {
  prv_check_caller(from_user);

  struct pbl_settings_file *store = prv_get_store(handle);
  if (store == nullptr) {
    return -EBADF;
  }
  pbl_settings_close(store);
  prv_release(handle);
  return 0;
}

PBL_SYSCALL(int, sys_moddable_store_get_len, (VAL, int, handle),
            (IN_BUF, const void *, key, key_len), (VAL, size_t, key_len)) {
  prv_check_caller(from_user);

  struct pbl_settings_file *store = prv_get_store(handle);
  if (store == nullptr) {
    return -EBADF;
  }
  return (key_len > PBL_SETTINGS_KEY_MAX_LEN) ? 0 : (int)pbl_settings_get_len(store, key, key_len);
}

PBL_SYSCALL(int, sys_moddable_store_get, (VAL, int, handle), (IN_BUF, const void *, key, key_len),
            (VAL, size_t, key_len), (OUT_BUF, void *, val, val_len), (VAL, size_t, val_len)) {
  prv_check_caller(from_user);

  struct pbl_settings_file *store = prv_get_store(handle);
  if (store == nullptr) {
    return -EBADF;
  }
  return (key_len > PBL_SETTINGS_KEY_MAX_LEN) ? -ENOENT
                                              : pbl_settings_get(store, key, key_len, val, val_len);
}

PBL_SYSCALL(int, sys_moddable_store_set, (VAL, int, handle), (IN_BUF, const void *, key, key_len),
            (VAL, size_t, key_len), (IN_BUF, const void *, val, val_len), (VAL, size_t, val_len)) {
  prv_check_caller(from_user);

  struct pbl_settings_file *store = prv_get_store(handle);
  // It checks the lengths
  return (store == nullptr) ? -EBADF : pbl_settings_set(store, key, key_len, val, val_len);
}

PBL_SYSCALL(int, sys_moddable_store_delete, (VAL, int, handle),
            (IN_BUF, const void *, key, key_len), (VAL, size_t, key_len)) {
  prv_check_caller(from_user);

  struct pbl_settings_file *store = prv_get_store(handle);
  return (store == nullptr) ? -EBADF : pbl_settings_delete(store, key, key_len);
}

typedef struct {
  uint8_t *buf;
  size_t size;
  size_t used;
} KeysContext;

static bool prv_add_key(struct pbl_settings_file *file, struct pbl_settings_record *info,
                        void *context) {
  KeysContext *ctx = context;
  const size_t key_size = 1 + (size_t)info->key_len;
  if (ctx->used + key_size <= ctx->size) {
    ctx->buf[ctx->used] = (uint8_t)info->key_len;
    pbl_settings_read_key(file, &ctx->buf[ctx->used + 1], info->key_len);
  }
  ctx->used += key_size;
  return true;
}

PBL_SYSCALL(int, sys_moddable_store_get_keys, (VAL, int, handle), (OUT_BUF, uint8_t *, buf, size),
            (VAL, size_t, size)) {
  prv_check_caller(from_user);

  struct pbl_settings_file *store = prv_get_store(handle);
  if (store == nullptr) {
    return -EBADF;
  }
  KeysContext ctx = {.buf = buf, .size = size};
  const int ret = pbl_settings_each(store, prv_add_key, &ctx);
  return (ret < 0) ? ret : (int)ctx.used;
}

// Debugger
////////////////////////////////////////////////////////////////////////////////////////////////////

static void prv_debug_drop_fragments(void) {
  while (s_debug_fragments != nullptr) {
    DebugFragment *next = s_debug_fragments->next;
    pbl_free(s_debug_fragments);
    s_debug_fragments = next;
  }
  s_debug_queued = 0;
}

static void prv_debug_send_end(void) {
  if (s_debug_send != nullptr) {
    pbl_pp_send_buffer_end(s_debug_send);
    s_debug_send = nullptr;
  }
}

static void prv_debug_disconnect(void) {
  pbl_mutex_lock(&s_debug_lock, PBL_FOREVER);
  s_debug_connected = false;
  prv_debug_drop_fragments();
  pbl_mutex_unlock(&s_debug_lock);
  prv_debug_send_end();
}

static void prv_debug_msg_callback(struct pbl_pp_session *session, const uint8_t *data,
                                   size_t length) {
  pbl_mutex_lock(&s_debug_lock, PBL_FOREVER);
  if (s_debug_connected) {
    DebugFragment *fragment = nullptr;
    if (length <= DEBUG_QUEUE_MAX_SIZE - s_debug_queued) {
      fragment = pbl_malloc(sizeof(*fragment) + length);
    }
    if (fragment == nullptr) {
      // The protocol does not survive a gap
      s_debug_connected = false;
      prv_debug_drop_fragments();
    } else {
      *fragment = (DebugFragment){.length = length};
      memcpy(fragment->bytes, data, length);
      DebugFragment **link = &s_debug_fragments;
      while (*link != nullptr) {
        link = &(*link)->next;
      }
      *link = fragment;
      s_debug_queued += length;
    }
  }
  pbl_mutex_unlock(&s_debug_lock);
}

PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_XSBUG, prv_debug_msg_callback);

PBL_SYSCALL(bool, sys_moddable_debug_connect) {
  prv_check_caller(from_user);

  const bool connected = app_log_is_bt_enabled() && pbl_pp_session_get_system() != nullptr;
  pbl_mutex_lock(&s_debug_lock, PBL_FOREVER);
  s_debug_connected = connected;
  pbl_mutex_unlock(&s_debug_lock);
  return connected;
}

PBL_SYSCALL(void, sys_moddable_debug_disconnect) {
  prv_check_caller(from_user);
  prv_debug_disconnect();
}

PBL_SYSCALL(bool, sys_moddable_debug_is_readable) {
  prv_check_caller(from_user);
  return s_debug_fragments != nullptr;
}

PBL_SYSCALL(int, sys_moddable_debug_receive, (OUT_BUF, void *, buf, size), (VAL, size_t, size)) {
  prv_check_caller(from_user);

  pbl_mutex_lock(&s_debug_lock, PBL_FOREVER);
  const bool connected = s_debug_connected;
  size_t use = 0;
  DebugFragment *fragment = s_debug_fragments;
  const bool is_empty = (fragment == nullptr);
  if (!is_empty) {
    use = PBL_MIN(size, fragment->length - fragment->offset);
    memcpy(buf, &fragment->bytes[fragment->offset], use);
    fragment->offset += use;
    if (fragment->offset == fragment->length) {
      s_debug_fragments = fragment->next;
      s_debug_queued -= fragment->length;
      pbl_free(fragment);
    }
  }
  pbl_mutex_unlock(&s_debug_lock);

  if (!connected) {
    return -ENOTCONN;
  }
  if (is_empty) {
    // The app can be stopped at a breakpoint: what waits for it is not stuck
    pbl_task_wdt_suspend(5000);
    pbl_thread_sleep(PBL_MSEC(10));
  }
  return (int)use;
}

PBL_SYSCALL(int, sys_moddable_debug_send, (IN_BUF, const void *, buf, len), (VAL, size_t, len),
            (VAL, bool, more)) {
  prv_check_caller(from_user);

  const uint8_t *data = buf;
  while (len > 0) {
    if (s_debug_send == nullptr) {
      struct pbl_pp_session *session = s_debug_connected ? pbl_pp_session_get_system() : nullptr;
      if (session == nullptr) {
        return -ENOTCONN;
      }
      // Leave room for others in the send buffers
      static const size_t RESERVED = 128;
      const size_t max = pbl_pp_send_buffer_max_payload(session);
      if (max <= RESERVED) {
        return -ENOTCONN;
      }
      s_debug_send_room = max - RESERVED;
      s_debug_send = pbl_pp_send_buffer_begin(session, PBL_PP_ENDPOINT_XSBUG, s_debug_send_room,
                                              PBL_PP_DEFAULT_TIMEOUT_MS);
      if (s_debug_send == nullptr) {
        return -ENOTCONN;
      }
    }

    const size_t use = PBL_MIN(len, s_debug_send_room);
    const bool written = pbl_pp_send_buffer_write(s_debug_send, data, use);
    data += use;
    len -= use;
    s_debug_send_room -= use;
    if (!written || s_debug_send_room == 0) {
      prv_debug_send_end();
    }
    if (!written) {
      return -ENOTCONN;
    }
  }

  if (!more) {
    prv_debug_send_end();
  }
  return 0;
}

// App info
////////////////////////////////////////////////////////////////////////////////////////////////////

PBL_SYSCALL(bool, sys_moddable_is_log_enabled) {
  prv_check_caller(from_user);
  return app_log_is_bt_enabled();
}

PBL_SYSCALL(void, sys_moddable_get_app_name, (OUT_BUF, char *, name, size), (VAL, size_t, size)) {
  prv_check_caller(from_user);
  snprintf(name, size, "%s", process_metadata_get_name(app_manager_get_current_app_md()));
}

PBL_SYSCALL(void, sys_moddable_get_serial_number, (OUT_BUF, char *, serial, size),
            (VAL, size_t, size)) {
  prv_check_caller(from_user);
  if (size > 0) {
    mfg_info_get_serialnumber(serial, size);
  }
}

// Fatal errors
////////////////////////////////////////////////////////////////////////////////////////////////////

//! An app gets to show one.
static bool s_fatal_error_shown;

typedef struct {
  bool is_watchface;
  char message[];
} FatalError;

static void prv_show_fatal_error(void *data) {
  FatalError *error = data;

  ExpandableDialog *dialog = expandable_dialog_create("");
  Dialog *base_dialog = expandable_dialog_get_dialog(dialog);
  expandable_dialog_set_header(dialog, "Alloy: Fatal Error");
  dialog_set_text(base_dialog, error->message);
  dialog_set_icon(base_dialog, RESOURCE_ID_GENERIC_WARNING_SMALL);
  dialog_set_fullscreen(base_dialog, true);
  expandable_dialog_show_action_bar(dialog, false);
  // A modal stays up until it is dismissed, whatever runs below it
  expandable_dialog_push(dialog, modal_manager_get_window_stack(ModalPriorityAlert));

  if (error->is_watchface) {
    watchface_set_default_install_id(INSTALL_ID_INVALID);
    watchface_launch_default(nullptr);
  }
  pbl_free(error);
}

PBL_SYSCALL(void, sys_moddable_show_fatal_error,
            (STRN, const char *, message, MODDABLE_FATAL_ERROR_MAX_LEN)) {
  prv_check_caller(from_user);

  if (s_fatal_error_shown) {
    return;
  }
  const size_t len = strnlen(message, MODDABLE_FATAL_ERROR_MAX_LEN);
  FatalError *error = pbl_malloc(sizeof(*error) + len + 1);
  if (error == nullptr) {
    return;
  }
  error->is_watchface = app_manager_is_watchface_running();
  memcpy(error->message, message, len);
  error->message[len] = '\0';
  s_fatal_error_shown = true;
  main_work_call(prv_show_fatal_error, error);
}

void moddable_app_cleanup(void) {
  for (int i = 0; i < MODDABLE_MAX_OPEN; i++) {
    OpenItem *item = s_open[i];
    if (item == nullptr) {
      continue;
    }
    if (item->is_store) {
      pbl_settings_close(&item->store);
    } else if (pbl_fs_discard(&item->file) == -EINVAL) {
      // Only a file being replaced can be discarded, keeping the complete version
      pbl_fs_close(&item->file);
    }
    prv_release(i + 1);
  }
  prv_dir_close();
  prv_debug_disconnect();
  s_fatal_error_shown = false;
}

#endif
