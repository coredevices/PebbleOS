/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>
#include <string.h>

#include <pbl/fs/fs.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>

#include <fake_pfs.h>
#include <fake_spi_flash.h>
#include <fff.h>
#include <pbl_arch_posix.h>
#include <pbl_test.h>
#include <pebble/applib/platform.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/events.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/resource/resource_storage.h>
#include <pebble/services/app_cache.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/services/process_management/app_storage.h>
#include <pebble/shell/normal/watchface.h>
#include <samsa_pbw_bottom.h>

PBL_LOG_MODULE_DEFINE(samsa, CONFIG_SAMSA_LOG_LEVEL);

// Fakes
///////////////////////////////////////////////////////////

#define APP_ID 42

static void prv_app_file_name(char *name, size_t len, AppInstallId id, PebbleTask task) {
  snprintf(name, len, "/app%d%s", (int)id, task == PebbleTask_Worker ? "w" : "a");
}

static void prv_res_file_name(char *name, size_t len, ResAppNum app_num) {
  snprintf(name, len, "/res%d", (int)app_num);
}

static AppDBEntry s_db_entry;

static int prv_app_db_insert(const uint8_t *key, int key_len, const uint8_t *val, int val_len) {
  pbl_test_assert_eq(val_len, sizeof(s_db_entry));
  memcpy(&s_db_entry, val, sizeof(s_db_entry));
  return 0;
}

static PebbleEvent s_isr_event;

static void prv_event_put_isr(PebbleEvent *e) {
  s_isr_event = *e;
}

static AppLaunchEventConfig s_launch;

static void prv_put_launch(const AppLaunchEventConfig *config) {
  s_launch = *config;
}

FAKE_VOID_FUNC(app_storage_get_file_name, char *, size_t, AppInstallId, PebbleTask);
FAKE_VOID_FUNC(resource_storage_get_file_name, char *, size_t, ResAppNum);
FAKE_VALUE_FUNC(int, app_cache_add_entry, AppInstallId, uint32_t);
FAKE_VOID_FUNC(watchface_set_default_install_id, AppInstallId);
FAKE_VOID_FUNC(app_manager_put_launch_app_event, const AppLaunchEventConfig *);
FAKE_VALUE_FUNC(int, app_db_insert, const uint8_t *, int, const uint8_t *, int);
FAKE_VALUE_FUNC(AppInstallId, app_db_get_install_id_for_uuid, const Uuid *);
FAKE_VOID_FUNC(launcher_task_add_callback, CallbackEventCallback, void *);
FAKE_VOID_FUNC(event_put_isr, PebbleEvent *);
FAKE_VALUE_FUNC(uint32_t, platform_get_features);
FAKE_VOID_FUNC(samsa_pbw_release, void *);

#define FAKES(FAKE)                      \
  FAKE(app_storage_get_file_name)        \
  FAKE(resource_storage_get_file_name)   \
  FAKE(app_cache_add_entry)              \
  FAKE(watchface_set_default_install_id) \
  FAKE(app_manager_put_launch_app_event) \
  FAKE(app_db_insert)                    \
  FAKE(app_db_get_install_id_for_uuid)   \
  FAKE(launcher_task_add_callback)       \
  FAKE(event_put_isr)                    \
  FAKE(platform_get_features)            \
  FAKE(samsa_pbw_release)

void pbl_posix_irq_run(void (*isr)(void *), void *arg) {
  isr(arg);
}

// Zip archives
///////////////////////////////////////////////////////////

#define ZIP_MAX 8192

typedef struct {
  const char *name;
  const uint8_t *data;
  uint32_t len;  // stored length
  uint32_t size; // uncompressed size
  uint16_t method;
} TestEntry;

static uint8_t s_zip[ZIP_MAX];

static size_t prv_put16(uint8_t *p, uint16_t v) {
  pbl_put_le16(v, p);
  return 2;
}

static size_t prv_put32(uint8_t *p, uint32_t v) {
  pbl_put_le32(v, p);
  return 4;
}

static size_t prv_build_zip(const TestEntry *entries, size_t count) {
  uint32_t local[16];
  size_t at = 0;
  memset(s_zip, 0, sizeof(s_zip));
  for (size_t i = 0; i < count; i++) {
    const TestEntry *e = &entries[i];
    const size_t name_len = strlen(e->name);
    local[i] = at;
    at += prv_put32(s_zip + at, 0x04034b50);
    at += 4; // version, flags
    at += prv_put16(s_zip + at, e->method);
    at += 8; // time, date, crc
    at += prv_put32(s_zip + at, e->len);
    at += prv_put32(s_zip + at, e->size);
    at += prv_put16(s_zip + at, name_len);
    at += prv_put16(s_zip + at, 0);
    memcpy(s_zip + at, e->name, name_len);
    at += name_len;
    if (e->len) {
      memcpy(s_zip + at, e->data, e->len);
    }
    at += e->len;
  }
  const size_t central = at;
  for (size_t i = 0; i < count; i++) {
    const TestEntry *e = &entries[i];
    const size_t name_len = strlen(e->name);
    at += prv_put32(s_zip + at, 0x02014b50);
    at += 6; // versions, flags
    at += prv_put16(s_zip + at, e->method);
    at += 8; // time, date, crc
    at += prv_put32(s_zip + at, e->len);
    at += prv_put32(s_zip + at, e->size);
    at += prv_put16(s_zip + at, name_len);
    at += prv_put16(s_zip + at, 0); // extra
    at += prv_put16(s_zip + at, 0); // comment
    at += 8;                        // disk, attributes
    at += prv_put32(s_zip + at, local[i]);
    memcpy(s_zip + at, e->name, name_len);
    at += name_len;
  }
  at += prv_put32(s_zip + at, 0x06054b50);
  at += 4; // disks
  at += prv_put16(s_zip + at, count);
  at += prv_put16(s_zip + at, count);
  at += prv_put32(s_zip + at, at - central - 12);
  at += prv_put32(s_zip + at, central);
  // a comment the end record is searched past
  at += prv_put16(s_zip + at, 3);
  memcpy(s_zip + at, "hi!", 3);
  at += 3;
  pbl_test_assert(at <= sizeof(s_zip));
  return at;
}

// Test data
///////////////////////////////////////////////////////////

#define APP_SIZE (sizeof(PebbleProcessInfo) + 16)

static uint8_t s_app[APP_SIZE];
// The app in one stored deflate block
static uint8_t s_app_deflated[5 + APP_SIZE];
static const uint8_t s_worker[] = "worker binary";
static const uint8_t s_res_default[] = "default pack";
static const uint8_t s_res_color[] = "color pack";
static const uint8_t s_res_small[] = "small pack";

// "pebble " 500 times, raw deflate
static const uint8_t s_text_deflated[] = {
  0xed, 0xc5, 0x21, 0x11, 0x00, 0x00, 0x08, 0x04, 0xb0, 0x2a, 0x64, 0xfb, 0x3b, 0x1c, 0x82, 0xfe,
  0x8a, 0x1a, 0x88, 0xcd, 0x6c, 0x3b, 0x99, 0xae, 0x95, 0x24, 0x49, 0x92, 0x24, 0xfd, 0xe9, 0x00,
};
#define TEXT_SIZE 3500

static void prv_init_app(uint32_t flags) {
  PebbleProcessInfo info = {
    .header = "PBLAPP",
    .sdk_version = {5, 86},
    .process_version = {1, 2},
    .name = "Test App",
    .icon_resource_id = 7,
    .flags = flags,
    .uuid = {.byte0 = 0xAB, .byte15 = 0xCD},
  };
  memcpy(s_app, &info, sizeof(info));
  for (size_t i = sizeof(info); i < APP_SIZE; i++) {
    s_app[i] = (uint8_t)i;
  }
  s_app_deflated[0] = 0x01;
  pbl_put_le16(APP_SIZE, &s_app_deflated[1]);
  pbl_put_le16((uint16_t)~APP_SIZE, &s_app_deflated[3]);
  memcpy(&s_app_deflated[5], s_app, APP_SIZE);
}

#define STORED(n, d) {.name = (n), .data = (d), .len = sizeof(d), .size = sizeof(d)}

static TestEntry prv_app_entry(const char *name) {
  return (TestEntry){.name = name, .data = s_app, .len = APP_SIZE, .size = APP_SIZE};
}

static void prv_check_file(const char *name, const void *data, size_t len) {
  struct pbl_fs_file file;
  pbl_test_assert_eq(pbl_fs_open(&file, name, PBL_FS_O_READ), 0);
  uint8_t buf[TEXT_SIZE];
  pbl_test_assert(len <= sizeof(buf));
  pbl_test_assert_eq(pbl_fs_read(&file, buf, sizeof(buf)), len);
  pbl_test_assert_mem_eq(buf, data, len);
  pbl_fs_close(&file);
}

static bool prv_file_exists(const char *name) {
  struct pbl_fs_file file;
  if (pbl_fs_open(&file, name, PBL_FS_O_READ) != 0) {
    return false;
  }
  pbl_fs_close(&file);
  return true;
}

// Offers the archive and runs what the install queues, up to writing the files
static bool prv_install(size_t len) {
  if (!samsa_pbw_install(s_zip, len)) {
    return false;
  }
  pbl_test_assert_eq(s_isr_event.type, PEBBLE_CALLBACK_EVENT);
  s_isr_event.callback.callback(s_isr_event.callback.data);
  if (launcher_task_add_callback_fake.call_count) {
    launcher_task_add_callback_fake.arg0_val(launcher_task_add_callback_fake.arg1_val);
  }
  return true;
}

PBL_TEST_SETUP(samsa_pbw) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  memset(&s_db_entry, 0, sizeof(s_db_entry));
  memset(&s_isr_event, 0, sizeof(s_isr_event));
  memset(&s_launch, 0, sizeof(s_launch));
  app_storage_get_file_name_fake.custom_fake = prv_app_file_name;
  resource_storage_get_file_name_fake.custom_fake = prv_res_file_name;
  app_db_insert_fake.custom_fake = prv_app_db_insert;
  app_db_get_install_id_for_uuid_fake.return_val = APP_ID;
  event_put_isr_fake.custom_fake = prv_event_put_isr;
  app_manager_put_launch_app_event_fake.custom_fake = prv_put_launch;
  platform_get_features_fake.return_val = 0;
  prv_init_app(0);
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST(samsa_pbw, installs_the_platform_app) {
  prv_init_app(PROCESS_INFO_WATCH_FACE);
  const TestEntry entries[] = {
    prv_app_entry("aplite/pebble-app.bin"),
    prv_app_entry("emery/pebble-app.bin"),
    STORED("emery/pebble-worker.bin", s_worker),
    STORED("emery/app_resources.pbpack", s_res_default),
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));

  pbl_test_assert_eq(app_db_insert_fake.call_count, 1);
  pbl_test_assert_str_eq(s_db_entry.name, "Test App");
  pbl_test_assert_eq(s_db_entry.uuid.byte0, 0xAB);
  pbl_test_assert_eq(s_db_entry.uuid.byte15, 0xCD);
  pbl_test_assert_eq(s_db_entry.icon_resource_id, 7);
  pbl_test_assert_eq(s_db_entry.app_version.major, 1);
  pbl_test_assert_eq(s_db_entry.sdk_version.minor, 86);
  pbl_test_assert_eq(s_db_entry.info_flags, PROCESS_INFO_WATCH_FACE);

  prv_check_file("/app42a", s_app, APP_SIZE);
  prv_check_file("/app42w", s_worker, sizeof(s_worker));
  prv_check_file("/res42", s_res_default, sizeof(s_res_default));
  pbl_test_assert_eq(app_cache_add_entry_fake.arg0_val, APP_ID);
  pbl_test_assert_eq(app_cache_add_entry_fake.arg1_val,
                     APP_SIZE + sizeof(s_worker) + sizeof(s_res_default));
  pbl_test_assert_eq(watchface_set_default_install_id_fake.arg0_val, APP_ID);
  pbl_test_assert_eq(s_launch.id, APP_ID);
  pbl_test_assert_eq(samsa_pbw_release_fake.call_count, 1);
  pbl_test_assert_ptr_eq(samsa_pbw_release_fake.arg0_val, s_zip);
}

PBL_TEST(samsa_pbw, falls_back_to_compatible_platforms) {
  // an SDK 2 app, in the root
  TestEntry entries[] = {
    prv_app_entry("pebble-app.bin"),
    STORED("app_resources.pbpack", s_res_default),
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  pbl_test_assert_eq(s_launch.id, APP_ID);
  // an app, not a watchface
  pbl_test_assert_eq(watchface_set_default_install_id_fake.call_count, 0);
  pbl_test_assert(!prv_file_exists("/app42w"));
  prv_check_file("/res42", s_res_default, sizeof(s_res_default));

  // basalt before the black and white platforms
  entries[0] = prv_app_entry("diorite/pebble-app.bin");
  const TestEntry two[] = {entries[0], prv_app_entry("basalt/pebble-app.bin")};
  app_db_insert_fake.call_count = 0;
  pbl_test_assert(prv_install(prv_build_zip(two, PBL_ARRAY_SIZE(two))));
  pbl_test_assert_eq(app_db_insert_fake.call_count, 1);
  // no resources
  pbl_test_assert_eq(app_cache_add_entry_fake.arg1_val, APP_SIZE);
}

PBL_TEST(samsa_pbw, picks_the_best_resource_pack) {
  const TestEntry entries[] = {
    prv_app_entry("emery/pebble-app.bin"),
    STORED("emery/app_resources.pbpack", s_res_default),
    STORED("emery/app_resources~round.pbpack", s_res_small),
    STORED("emery/app_resources~300w~300h.pbpack", s_res_small),
    STORED("emery/app_resources~144w~168h.pbpack", s_res_small),
    STORED("emery/app_resources~color~200w~228h.pbpack", s_res_color),
    STORED("emery/app_resources~color~144w.pbpack", s_res_small),
    STORED("emery/app_resources~bogus.pbpack", s_res_small),
    STORED("emery/app_resources~12x.pbpack", s_res_small),
    STORED("emery/app_resources~200w", s_res_small),
    STORED("emery/app_resourcesXcolor.pbpack", s_res_small),
    STORED("emery/app_resources~.pbpack", s_res_small),
    STORED("emery/app_resources~200.pbpack", s_res_small),
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  prv_check_file("/res42", s_res_color, sizeof(s_res_color));
}

PBL_TEST(samsa_pbw, picks_the_larger_pack_of_the_same_kind) {
  const TestEntry entries[] = {
    prv_app_entry("emery/pebble-app.bin"),
    STORED("emery/app_resources~color~144w.pbpack", s_res_small),
    STORED("emery/app_resources~color~200w~100h.pbpack", s_res_default),
    STORED("emery/app_resources~color~200w~228h.pbpack", s_res_color),
    STORED("emery/app_resources~color~200w~200h.pbpack", s_res_small),
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  prv_check_file("/res42", s_res_color, sizeof(s_res_color));
}

PBL_TEST(samsa_pbw, installs_a_flexible_binary) {
  // mic and health
  platform_get_features_fake.return_val = (1u << 0) | (1u << 3);
  const TestEntry entries[] = {
    prv_app_entry("any/pebble-app.bin"),
    prv_app_entry("rect-color+mic/pebble-app.bin"),
    prv_app_entry("rect-color+mic+health/pebble-app.bin"),
    STORED("rect-color+mic+health/app_resources.pbpack", s_res_color),
    // requires a feature the platform lacks
    prv_app_entry("rect-color+mic+health+compass/pebble-app.bin"),
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  prv_check_file("/res42", s_res_color, sizeof(s_res_color));

  // only a less specific class
  const TestEntry any[] = {
    prv_app_entry("any-bw/pebble-app.bin"),
    STORED("any-bw/app_resources.pbpack", s_res_small),
  };
  pbl_test_assert(prv_install(prv_build_zip(any, PBL_ARRAY_SIZE(any))));
  prv_check_file("/res42", s_res_small, sizeof(s_res_small));
}

PBL_TEST(samsa_pbw, inflates_deflated_entries) {
  const TestEntry entries[] = {
    {.name = "emery/pebble-app.bin",
     .data = s_app_deflated,
     .len = sizeof(s_app_deflated),
     .size = APP_SIZE,
     .method = 8},
    {.name = "emery/app_resources.pbpack",
     .data = s_text_deflated,
     .len = sizeof(s_text_deflated),
     .size = TEXT_SIZE,
     .method = 8},
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  prv_check_file("/app42a", s_app, APP_SIZE);
  static uint8_t text[TEXT_SIZE];
  for (size_t i = 0; i < TEXT_SIZE; i++) {
    text[i] = "pebble "[i % 7];
  }
  prv_check_file("/res42", text, TEXT_SIZE);
  pbl_test_assert_eq(s_launch.id, APP_ID);
}

PBL_TEST(samsa_pbw, rejects_a_wrong_inflated_size) {
  const TestEntry entries[] = {
    prv_app_entry("emery/pebble-app.bin"),
    {.name = "emery/app_resources.pbpack",
     .data = s_text_deflated,
     .len = sizeof(s_text_deflated),
     .size = 100,
     .method = 8},
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  pbl_test_assert(!prv_file_exists("/res42"));
  pbl_test_assert_eq(app_cache_add_entry_fake.call_count, 0);
  pbl_test_assert_eq(app_manager_put_launch_app_event_fake.call_count, 0);
  pbl_test_assert_eq(samsa_pbw_release_fake.call_count, 1);
}

PBL_TEST(samsa_pbw, rejects_an_empty_entry) {
  const uint8_t nothing[1] = {};
  const TestEntry entries[] = {
    prv_app_entry("emery/pebble-app.bin"),
    {.name = "emery/pebble-worker.bin", .data = nothing, .len = 0, .size = 0},
  };
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  pbl_test_assert(!prv_file_exists("/app42w"));
  pbl_test_assert_eq(app_manager_put_launch_app_event_fake.call_count, 0);
}

PBL_TEST(samsa_pbw, cache_failure_does_not_launch) {
  app_cache_add_entry_fake.return_val = -1;
  const TestEntry entries[] = {prv_app_entry("emery/pebble-app.bin")};
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  pbl_test_assert_eq(app_manager_put_launch_app_event_fake.call_count, 0);
  pbl_test_assert_eq(samsa_pbw_release_fake.call_count, 1);
}

PBL_TEST(samsa_pbw, rejects_what_is_not_an_app) {
  // no app for this platform
  const TestEntry chalk[] = {prv_app_entry("chalk/pebble-app.bin")};
  pbl_test_assert(prv_install(prv_build_zip(chalk, PBL_ARRAY_SIZE(chalk))));
  pbl_test_assert_eq(app_db_insert_fake.call_count, 0);
  pbl_test_assert_eq(samsa_pbw_release_fake.call_count, 1);

  // too short for a header
  const TestEntry short_app[] = {STORED("emery/pebble-app.bin", s_worker)};
  pbl_test_assert(prv_install(prv_build_zip(short_app, PBL_ARRAY_SIZE(short_app))));
  pbl_test_assert_eq(app_db_insert_fake.call_count, 0);

  // no magic
  s_app[0] = 'X';
  const TestEntry bad[] = {prv_app_entry("emery/pebble-app.bin")};
  pbl_test_assert(prv_install(prv_build_zip(bad, PBL_ARRAY_SIZE(bad))));
  pbl_test_assert_eq(app_db_insert_fake.call_count, 0);

  // a deflated header that is not deflate
  const uint8_t junk[] = {0xff, 0xff, 0xff, 0xff};
  const TestEntry broken[] = {
    {.name = "emery/pebble-app.bin", .data = junk, .len = 4, .size = APP_SIZE, .method = 8},
  };
  pbl_test_assert(prv_install(prv_build_zip(broken, PBL_ARRAY_SIZE(broken))));
  pbl_test_assert_eq(app_db_insert_fake.call_count, 0);

  // an unsupported compression
  prv_init_app(0);
  TestEntry bzip = prv_app_entry("emery/pebble-app.bin");
  bzip.method = 12;
  pbl_test_assert(prv_install(prv_build_zip(&bzip, 1)));
  pbl_test_assert_eq(app_db_insert_fake.call_count, 0);
  pbl_test_assert_eq(samsa_pbw_release_fake.call_count, 5);
}

PBL_TEST(samsa_pbw, app_database_failure) {
  app_db_insert_fake.custom_fake = NULL;
  app_db_insert_fake.return_val = -5;
  const TestEntry entries[] = {prv_app_entry("emery/pebble-app.bin")};
  pbl_test_assert(prv_install(prv_build_zip(entries, PBL_ARRAY_SIZE(entries))));
  pbl_test_assert_eq(launcher_task_add_callback_fake.call_count, 0);
  pbl_test_assert(!prv_file_exists("/app42a"));
  pbl_test_assert_eq(samsa_pbw_release_fake.call_count, 1);
}

PBL_TEST(samsa_pbw, rejects_broken_archives) {
  const TestEntry entries[] = {prv_app_entry("emery/pebble-app.bin")};
  size_t len = prv_build_zip(entries, PBL_ARRAY_SIZE(entries));

  // too short, or no end record
  pbl_test_assert(prv_install(10));
  pbl_test_assert(prv_install(len - 25));

  // the central directory points past the end
  const size_t eocd = len - 22 - 3;
  pbl_put_le32(len, s_zip + eocd + 16);
  pbl_test_assert(prv_install(len));

  // a central entry pointing to a bad local header
  len = prv_build_zip(entries, PBL_ARRAY_SIZE(entries));
  const size_t central = pbl_get_le32(s_zip + eocd + 16);
  pbl_put_le32(1, s_zip + central + 42);
  pbl_test_assert(prv_install(len));

  // a name running past the end
  len = prv_build_zip(entries, PBL_ARRAY_SIZE(entries));
  pbl_put_le16(0xffff, s_zip + central + 28);
  pbl_test_assert(prv_install(len));

  // data running past the end
  len = prv_build_zip(entries, PBL_ARRAY_SIZE(entries));
  pbl_put_le32(0x10000, s_zip + central + 20);
  pbl_test_assert(prv_install(len));

  pbl_test_assert_eq(app_db_insert_fake.call_count, 0);
  pbl_test_assert_eq(samsa_pbw_release_fake.call_count, 6);
}

PBL_TEST(samsa_pbw, one_install_at_a_time) {
  const TestEntry entries[] = {prv_app_entry("emery/pebble-app.bin")};
  const size_t len = prv_build_zip(entries, PBL_ARRAY_SIZE(entries));
  pbl_test_assert(samsa_pbw_install(s_zip, len));
  // busy until the first is done
  pbl_test_assert(!samsa_pbw_install(s_zip, len));
  s_isr_event.callback.callback(s_isr_event.callback.data);
  launcher_task_add_callback_fake.arg0_val(launcher_task_add_callback_fake.arg1_val);
  pbl_test_assert(samsa_pbw_install(s_zip, len));
  s_isr_event.callback.callback(s_isr_event.callback.data);
  launcher_task_add_callback_fake.arg0_val(launcher_task_add_callback_fake.arg1_val);
  pbl_test_assert_eq(app_manager_put_launch_app_event_fake.call_count, 2);
}
