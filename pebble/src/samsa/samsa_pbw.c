/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

// Installing a .pbw handed over by the host, as a phone would: the app's
// binaries and resources go into the filesystem, its record into the app
// database, and then it launches.

#include "samsa_pbw_bottom.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <pbl_arch_posix.h>
#include <pebble/applib/platform.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/resource/resource_storage.h>
#include <pebble/services/app_cache.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/process_management/app_storage.h>
#include <pebble/shell/normal/watchface.h>
#include <uzlib.h>

PBL_LOG_MODULE_DECLARE(samsa, CONFIG_SAMSA_LOG_LEVEL);

// The platform directories of a .pbw to take an app from, best first: the
// platform's own, then those of the platforms whose apps fit this one, as
// docs/sdk/platforms.md ranks them, then the root, where 2.x apps are. By
// name: a directory is not read for what it says of its platform. A
// flexible binary of this platform's class comes after the first.
static const char *const s_platforms[] = {
  CONFIG_PLATFORM_NAME "/",
#if defined(CONFIG_PLATFORM_ROUND)
#if CONFIG_PLATFORM_DISPLAY_WIDTH >= 260 && CONFIG_PLATFORM_DISPLAY_HEIGHT >= 260 && \
    CONFIG_PLATFORM_MAX_APP_MEMORY_SIZE >= 131072
  "gabbro/",
#endif
  "chalk/",
#else
#if defined(CONFIG_PLATFORM_COLOR)
#if CONFIG_PLATFORM_DISPLAY_WIDTH >= 200 && CONFIG_PLATFORM_DISPLAY_HEIGHT >= 228 && \
    CONFIG_PLATFORM_MAX_APP_MEMORY_SIZE >= 131072
  "emery/",
#endif
  "basalt/",
#endif
  "flint/",
  "diorite/",
  "aplite/",
  "",
#endif
};

typedef struct {
  const uint8_t *data;
  uint32_t compressed_size;
  uint32_t size;
  uint16_t method;
} ZipEntry;

// One install at a time: the host offers the next once this is done.
typedef struct {
  bool busy;
  const uint8_t *pbw;
  size_t len;
  ZipEntry app;
  ZipEntry worker;
  ZipEntry res;
  PebbleProcessInfo info;
  AppInstallId id;
} Install;

static Install s_install;

// ----------------------------------------------------------------------------
// Zip

//! Find a file in the zip's central directory.
static bool prv_zip_find(const uint8_t *zip, size_t len, const char *name, ZipEntry *out) {
  // The end of central directory record, before an optional comment.
  if (len < 22) {
    return false;
  }
  size_t eocd = len - 22;
  while (pbl_get_le32(zip + eocd) != 0x06054b50) {
    if (eocd == 0 || len - eocd > 22 + 0xffff) {
      return false;
    }
    eocd--;
  }
  const uint16_t count = pbl_get_le16(zip + eocd + 10);
  size_t at = pbl_get_le32(zip + eocd + 16);
  const size_t name_len = strlen(name);
  for (uint16_t i = 0; i < count; i++) {
    if (at + 46 > len || pbl_get_le32(zip + at) != 0x02014b50) {
      return false;
    }
    const uint16_t this_len = pbl_get_le16(zip + at + 28);
    const size_t next =
        at + 46 + this_len + pbl_get_le16(zip + at + 30) + pbl_get_le16(zip + at + 32);
    if (next > len) {
      return false;
    }
    if (this_len == name_len && memcmp(zip + at + 46, name, name_len) == 0) {
      const size_t local = pbl_get_le32(zip + at + 42);
      if (local + 30 > len || pbl_get_le32(zip + local) != 0x04034b50) {
        return false;
      }
      const size_t data =
          local + 30 + pbl_get_le16(zip + local + 26) + pbl_get_le16(zip + local + 28);
      *out = (ZipEntry){
        .data = zip + data,
        .compressed_size = pbl_get_le32(zip + at + 20),
        .size = pbl_get_le32(zip + at + 24),
        .method = pbl_get_le16(zip + at + 10),
      };
      return data + out->compressed_size <= len && (out->method == 0 || out->method == 8);
    }
    at = next;
  }
  return false;
}

#if defined(CONFIG_PLATFORM_ROUND)
#define DISPLAY_SHAPE    "round"
#define DISPLAY_IS_ROUND true
#else
#define DISPLAY_SHAPE    "rect"
#define DISPLAY_IS_ROUND false
#endif
#if defined(CONFIG_PLATFORM_COLOR)
#define DISPLAY_IS_COLOR true
#else
#define DISPLAY_IS_COLOR false
#endif

//! What a resource pack is for, from what follows "app_resources" in its name.
typedef struct {
  bool round; //!< Round displays only
  bool color; //!< Colour displays only
  //! The display it is for at least. A side without a tag is 0.
  unsigned width;
  unsigned height;
} PackTags;

static bool prv_take(const char *tags, size_t len, size_t *at, const char *word) {
  const size_t word_len = strlen(word);
  if (len - *at < word_len || memcmp(tags + *at, word, word_len) != 0) {
    return false;
  }
  *at += word_len;
  return true;
}

//! "~round~color~200w~228h.pbpack"
static bool prv_pack_tags(const char *tags, size_t len, PackTags *out) {
  static const char suffix[] = ".pbpack";
  const size_t suffix_len = sizeof(suffix) - 1;
  if (len < suffix_len || memcmp(tags + len - suffix_len, suffix, suffix_len) != 0) {
    return false;
  }
  len -= suffix_len;
  *out = (PackTags){};
  size_t at = 0;
  while (at < len) {
    if (tags[at++] != '~') {
      return false;
    }
    if (prv_take(tags, len, &at, "round")) {
      out->round = true;
      continue;
    }
    if (prv_take(tags, len, &at, "color")) {
      out->color = true;
      continue;
    }
    unsigned value = 0;
    size_t digits = 0;
    while (at < len && tags[at] >= '0' && tags[at] <= '9' && digits < 5) {
      value = value * 10 + (unsigned)(tags[at++] - '0');
      digits++;
    }
    if (digits == 0 || at >= len) {
      return false;
    }
    if (tags[at] == 'w') {
      out->width = value;
    } else if (tags[at] == 'h') {
      out->height = value;
    } else {
      return false;
    }
    at++;
  }
  return true;
}

//! Whether a display takes one pack before another: one for its shape, then one for colour
//! displays, then the one for the larger display.
static bool prv_pack_is_better(const PackTags *a, const PackTags *b) {
  if (a->round != b->round) {
    return a->round;
  }
  if (a->color != b->color) {
    return a->color;
  }
  return (a->width != b->width) ? (a->width > b->width) : (a->height > b->height);
}

//! The resource pack of a directory for this kind of display and the largest one that is no
//! larger than it: what whoever installs a pbw sends in place of the default pack.
static bool prv_zip_find_resource_pack(const uint8_t *zip, size_t len, const char *directory,
                                       char *name, size_t name_size) {
  if (len < 22) {
    return false;
  }
  size_t eocd = len - 22;
  while (pbl_get_le32(zip + eocd) != 0x06054b50) {
    if (eocd == 0 || len - eocd > 22 + 0xffff) {
      return false;
    }
    eocd--;
  }
  char prefix[128];
  const size_t prefix_len = (size_t)snprintf(prefix, sizeof(prefix), "%sapp_resources", directory);
  bool found = false;
  PackTags best = {};
  const uint16_t count = pbl_get_le16(zip + eocd + 10);
  size_t at = pbl_get_le32(zip + eocd + 16);
  for (uint16_t i = 0; i < count; i++) {
    if (at + 46 > len || pbl_get_le32(zip + at) != 0x02014b50) {
      break;
    }
    const uint16_t this_len = pbl_get_le16(zip + at + 28);
    const size_t next =
        at + 46 + this_len + pbl_get_le16(zip + at + 30) + pbl_get_le16(zip + at + 32);
    if (next > len) {
      break;
    }
    const char *this_name = (const char *)zip + at + 46;
    PackTags tags;
    // The one without tags is the default pack.
    if (this_len > prefix_len && this_len < name_size &&
        memcmp(this_name, prefix, prefix_len) == 0 &&
        prv_pack_tags(this_name + prefix_len, this_len - prefix_len, &tags) &&
        (tags.round || tags.color || (tags.width + tags.height > 0)) &&
        (!tags.round || DISPLAY_IS_ROUND) && (!tags.color || DISPLAY_IS_COLOR) &&
        tags.width <= CONFIG_PLATFORM_DISPLAY_WIDTH &&
        tags.height <= CONFIG_PLATFORM_DISPLAY_HEIGHT &&
        (!found || prv_pack_is_better(&tags, &best))) {
      found = true;
      best = tags;
      memcpy(name, this_name, this_len);
      name[this_len] = '\0';
    }
    at = next;
  }
  return found;
}

//! Inflate or copy a zip entry into a new file, in chunks.
static bool prv_write_file(const char *name, const ZipEntry *entry) {
  pbl_fs_unlink(name);
  struct pbl_fs_file file;
  int ret = pbl_fs_open(&file, name, PBL_FS_O_RDWR | PBL_FS_O_CREATE);
  if (ret == 0) {
    ret = (entry->size > 0) ? pbl_fs_truncate(&file, entry->size) : -EINVAL;
    if (ret < 0) {
      pbl_fs_close(&file);
    }
  }
  if (ret < 0) {
    PBL_LOG_ERR("Could not create %s: %d", name, ret);
    return false;
  }
  bool ok = true;
  if (entry->method == 0) {
    ok = pbl_fs_write(&file, entry->data, entry->size) == (int)entry->size;
  } else {
    // Deflate refers back up to 32 KiB, which the dictionary ring keeps.
    const size_t dict_size = 32 * 1024, chunk_size = 1024;
    uint8_t *dict = pbl_malloc(dict_size);
    uint8_t *chunk = pbl_malloc(chunk_size);
    TINF_DATA *d = pbl_malloc(sizeof(*d));
    ok = dict && chunk && d;
    if (ok) {
      uzlib_init();
      uzlib_uncompress_init(d, dict, dict_size);
      d->source = entry->data;
      d->source_limit = entry->data + entry->compressed_size;
      d->source_read_cb = nullptr;
      size_t written = 0;
      for (;;) {
        d->dest_start = d->dest = chunk;
        d->dest_limit = chunk + chunk_size;
        const int res = uzlib_uncompress(d);
        const size_t n = d->dest - chunk;
        if (n && pbl_fs_write(&file, chunk, n) != (int)n) {
          ok = false;
          break;
        }
        written += n;
        if (res == TINF_DONE) {
          break;
        }
        if (res < 0 || written > entry->size) {
          ok = false;
          break;
        }
      }
      ok = ok && written == entry->size;
    }
    pbl_free(d);
    pbl_free(chunk);
    pbl_free(dict);
  }
  pbl_fs_close(&file);
  if (!ok) {
    PBL_LOG_ERR("Could not write %s", name);
    pbl_fs_unlink(name);
  }
  return ok;
}

// ----------------------------------------------------------------------------
// Installing

static void prv_finish(Install *install) {
  samsa_pbw_release((void *)install->pbw);
  *install = (Install){};
}

//! Write the files and launch, on Main, after the app database's
//! callbacks: those of an upgrade delete the files an earlier version left.
static void prv_install_files(void *data) {
  Install *install = data;
  char name[APP_FILENAME_MAX_LENGTH];
  bool ok = true;
  app_storage_get_file_name(name, sizeof(name), install->id, PebbleTask_App);
  ok = ok && prv_write_file(name, &install->app);
  if (ok && install->worker.data) {
    app_storage_get_file_name(name, sizeof(name), install->id, PebbleTask_Worker);
    ok = prv_write_file(name, &install->worker);
  }
  if (ok && install->res.data) {
    resource_storage_get_file_name(name, sizeof(name), install->id);
    ok = prv_write_file(name, &install->res);
  }
  if (ok) {
    const uint32_t total = install->app.size + install->worker.size + install->res.size;
    ok = app_cache_add_entry(install->id, total) == 0;
  }
  if (ok) {
    PBL_LOG_INFO("Installed %s as app %" PRId32, install->info.name, install->id);
    if (install->info.flags & PROCESS_INFO_WATCH_FACE) {
      watchface_set_default_install_id(install->id);
    }
    app_manager_put_launch_app_event(&(AppLaunchEventConfig){.id = install->id});
  }
  prv_finish(install);
}

// The directory of a flexible binary is named after its class and the
// resource tags of the features it requires, in the order of
// PebblePlatformFeature: rect-color+mic+health. Its class is a shape and a
// colour depth, either of which may be "any", and "any" for both.
//
// The classes this platform runs, as docs/sdk/platforms.md ranks them: of
// its colour depth, of both, and in black and white. In each the one of
// its shape, then the one of both shapes.
static const char *const s_flexible_classes[][2] = {
#if defined(CONFIG_PLATFORM_COLOR)
  {DISPLAY_SHAPE "-color", "any-color"},
  {DISPLAY_SHAPE "-any", "any"},
  {DISPLAY_SHAPE "-bw", "any-bw"},
#else
  {DISPLAY_SHAPE "-bw", "any-bw"},
  {DISPLAY_SHAPE "-any", "any"},
#endif
};

// By bit of PebblePlatformFeature. One without a tag cannot be required.
static const char *const s_feature_tags[] = {
  "mic", "strap", "strappower", "health", "compass", "touch", nullptr, "speaker", "barometer",
};

//! The flexible binary this platform runs first: of the classes that come
//! first, the one that requires the most of the features the platform has.
static bool prv_find_flexible(Install *install, char *directory, size_t size) {
  const uint32_t has = platform_get_features();
  for (unsigned rank = 0; rank < PBL_ARRAY_SIZE(s_flexible_classes); rank++) {
    int best = -1;
    for (uint32_t requires = 0; requires < (1u << PBL_ARRAY_SIZE(s_feature_tags)); requires++) {
      const int count = PBL_POPCOUNT(requires);
      if ((requires & ~has) || count <= best) {
        continue;
      }
      char tags[80] = "";
      int at = 0;
      bool tagged = true;
      for (unsigned bit = 0; bit < PBL_ARRAY_SIZE(s_feature_tags); bit++) {
        if (!(requires & (1u << bit))) {
          continue;
        }
        if (!s_feature_tags[bit]) {
          tagged = false;
          break;
        }
        at += snprintf(tags + at, sizeof(tags) - at, "+%s", s_feature_tags[bit]);
      }
      if (!tagged) {
        continue;
      }
      for (unsigned i = 0; i < PBL_ARRAY_SIZE(s_flexible_classes[rank]); i++) {
        char file[128];
        snprintf(file, sizeof(file), "%s%s/pebble-app.bin", s_flexible_classes[rank][i], tags);
        ZipEntry app;
        if (prv_zip_find(install->pbw, install->len, file, &app)) {
          best = count;
          install->app = app;
          snprintf(directory, size, "%s%s/", s_flexible_classes[rank][i], tags);
          break;
        }
      }
    }
    if (best >= 0) {
      return true;
    }
  }
  return false;
}

static void prv_install(void *data) {
  Install *install = data;
  const char *platform = nullptr;
  char flexible[96];
  char name[128];
  for (unsigned i = 0; i < PBL_ARRAY_SIZE(s_platforms) && !platform; i++) {
    snprintf(name, sizeof(name), "%spebble-app.bin", s_platforms[i]);
    if (prv_zip_find(install->pbw, install->len, name, &install->app)) {
      platform = s_platforms[i];
    } else if (i == 0 && prv_find_flexible(install, flexible, sizeof(flexible))) {
      platform = flexible;
    }
  }
  if (!platform) {
    PBL_LOG_ERR("No app in the .pbw for this platform");
    prv_finish(install);
    return;
  }
  snprintf(name, sizeof(name), "%spebble-worker.bin", platform);
  prv_zip_find(install->pbw, install->len, name, &install->worker);
  if (!prv_zip_find_resource_pack(install->pbw, install->len, platform, name, sizeof(name))) {
    snprintf(name, sizeof(name), "%sapp_resources.pbpack", platform);
  }
  prv_zip_find(install->pbw, install->len, name, &install->res);

  // The app's header is all the app database takes, and it is stored first.
  uint8_t header[sizeof(PebbleProcessInfo)];
  const ZipEntry head = {
    .data = install->app.data,
    .compressed_size = install->app.compressed_size,
    .size = sizeof(header),
    .method = install->app.method,
  };
  bool ok = install->app.size >= sizeof(header);
  if (ok && head.method == 0) {
    memcpy(header, head.data, sizeof(header));
  } else if (ok) {
    uint8_t *dict = pbl_malloc(32 * 1024);
    TINF_DATA *d = pbl_malloc(sizeof(*d));
    ok = dict && d;
    if (ok) {
      uzlib_init();
      uzlib_uncompress_init(d, dict, 32 * 1024);
      d->source = head.data;
      d->source_limit = head.data + head.compressed_size;
      d->source_read_cb = nullptr;
      d->dest_start = d->dest = header;
      d->dest_limit = header + sizeof(header);
      ok = uzlib_uncompress(d) >= 0 && d->dest == d->dest_limit;
    }
    pbl_free(d);
    pbl_free(dict);
  }
  memcpy(&install->info, header, sizeof(install->info));
  if (!ok || strncmp(install->info.header, "PBLAPP", sizeof(install->info.header)) != 0) {
    PBL_LOG_ERR("Not a Pebble app");
    prv_finish(install);
    return;
  }

  AppDBEntry entry = {
    .info_flags = install->info.flags,
    .icon_resource_id = install->info.icon_resource_id,
    .app_version = install->info.process_version,
    .sdk_version = install->info.sdk_version,
  };
  memcpy(&entry.uuid, &install->info.uuid, sizeof(entry.uuid));
  strncpy(entry.name, install->info.name, PBL_MIN(sizeof(entry.name), sizeof(install->info.name)));
  const int rv = app_db_insert((const uint8_t *)&entry.uuid, sizeof(entry.uuid),
                               (const uint8_t *)&entry, sizeof(entry));
  if (rv != 0) {
    PBL_LOG_ERR("Could not add %s to the app database: %d", install->info.name, rv);
    prv_finish(install);
    return;
  }
  install->id = app_db_get_install_id_for_uuid(&entry.uuid);
  launcher_task_add_callback(prv_install_files, install);
}

//! On Main, which takes events once the launcher runs, after the
//! services an install needs have started. The work itself goes to the
//! background work queue.
static void prv_install_when_ready(void *data) {
  pbl_sys_work_call(prv_install, data);
}

static void prv_install_isr(void *arg) {
  bool *accepted = arg;
  *accepted = !s_install.busy;
  if (*accepted) {
    s_install.busy = true;
    event_put_isr(&(PebbleEvent){
      .type = PEBBLE_CALLBACK_EVENT,
      .callback = {.callback = prv_install_when_ready, .data = &s_install},
    });
  }
}

bool samsa_pbw_install(const void *pbw, size_t len) {
  bool accepted = false;
  if (!s_install.busy) {
    s_install.pbw = pbw;
    s_install.len = len;
    pbl_posix_irq_run(prv_install_isr, &accepted);
  }
  return accepted;
}
