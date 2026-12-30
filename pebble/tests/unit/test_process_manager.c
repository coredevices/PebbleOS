/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/graphics.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/blob_db/app_db.h>
#include <pebble/syscalls.h>

// Fakes
#include <fake_pebble_tasks.h>
#include <stubs_app_cache.h>
#include <stubs_app_manager.h>

// Stubs

// Linker symbols: the *_end__ labels must sit right after their region.
#define SYM_STR_NX(x) #x
#define SYM_STR(x)    SYM_STR_NX(x)
#define SYM(x)        SYM_STR(__USER_LABEL_PREFIX__) #x

__asm__(".data\n"
        ".globl " SYM(__APP_RAM__) "\n" SYM(__APP_RAM__) ":\n.space 1024 * 128\n"
        ".globl " SYM(__APP_RAM_end__) "\n" SYM(__APP_RAM_end__) ":\n"
        ".globl " SYM(__WORKER_RAM__) "\n" SYM(__WORKER_RAM__) ":\n.space 1024 * 12\n"
        ".globl " SYM(__WORKER_RAM_end__) "\n" SYM(__WORKER_RAM_end__) ":\n.space 1\n"
        ".text\n");

extern char __APP_RAM__[];
extern char __APP_RAM_end__[];

typedef struct {
  AppInstallEntry entry;
  bool should_pass;
} AppInstallEntryTestCase;

static AppInstallEntryTestCase s_test_cases[] = {
  {.entry =
       (AppInstallEntry){
         .install_id = 1,
         .sdk_version =
             (Version){
               .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR,
               .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR
             }
       },
   .should_pass = true},
  {.entry =
       (AppInstallEntry){
         .install_id = 2,
         .sdk_version =
             (Version){
               .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR - 1,
               .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR
             }
       },
   .should_pass = false},
  {.entry =
       (AppInstallEntry){
         .install_id = 3,
         .sdk_version =
             (Version){
               .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR + 1,
               .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR
             }
       },
   .should_pass = false},
  {.entry =
       (AppInstallEntry){
         .install_id = 4,
         .sdk_version =
             (Version){
               .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR,
               .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR - 10
             }
       },
   .should_pass = true},
  {.entry =
       (AppInstallEntry){
         .install_id = 5,
         .sdk_version =
             (Version){
               .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR,
               .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR + 10
             }
       },
   .should_pass = false},
  {.entry =
       (AppInstallEntry){
         .install_id = 6,
         .sdk_version =
             (Version){
               .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR + 1,
               .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR + 10
             }
       },
   .should_pass = false},
  {.entry =
       (AppInstallEntry){
         .install_id = 7,
         .sdk_version =
             (Version){
               .major = PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR - 1,
               .minor = PROCESS_INFO_CURRENT_SDK_VERSION_MINOR - 10
             }
       },
   .should_pass = false}
};

PlatformType process_metadata_get_app_sdk_platform(const PebbleProcessMd *md) {
  pbl_test_fail("should not be called");
  return (PlatformType)-1;
}

uint32_t pbl_msgq_num_used(const struct pbl_msgq *q) {
  return 0;
}

static int s_pbl_msgq_get__interrupted_count;
static struct pbl_task_call s_pbl_msgq_get__call;
int pbl_msgq_get(struct pbl_msgq *q, void *msg, pbl_timeout_t timeout) {
  if (s_pbl_msgq_get__interrupted_count > 0) {
    s_pbl_msgq_get__interrupted_count--;
    return -EINTR;
  }
  *(struct pbl_task_call *)msg = s_pbl_msgq_get__call;
  return 0;
}

int pbl_msgq_put(struct pbl_msgq *q, const void *msg, pbl_timeout_t timeout) {
  return 0;
}

void pebble_task_unregister(PebbleTask task) {
}

bool app_install_entry_is_watchface(const AppInstallEntry *entry) {
  return false;
}

static int s_watchface_launch_default__callcount;
void watchface_launch_default(const CompositorTransition *animation) {
  s_watchface_launch_default__callcount++;
}

static AppInstallId s_default_watchface;
static bool s_watchface_set_default_install_id__fails;
void watchface_set_default_install_id(const AppInstallId app_id) {
  if (!s_watchface_set_default_install_id__fails) {
    s_default_watchface = app_id;
  }
}

AppInstallId watchface_get_default_install_id(void) {
  return s_default_watchface;
}

AppInstallId app_install_get_id_for_uuid(const Uuid *uuid) {
  return 1;
}

bool app_install_get_entry_for_install_id(AppInstallId install_id, AppInstallEntry *entry) {
  *entry = s_test_cases[install_id - 1].entry;
  return true;
}

bool app_install_id_from_app_db(AppInstallId id) {
  return (id > INSTALL_ID_INVALID);
}

bool app_install_entry_is_SDK_compatible(const AppInstallEntry *entry) {
  return (entry->sdk_version.major == PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR &&
          entry->sdk_version.minor <= PROCESS_INFO_CURRENT_SDK_VERSION_MINOR);
}

static PebbleProcessMd *s_app_install_get_md__result;
const PebbleProcessMd *app_install_get_md(AppInstallId id, bool worker) {
  return s_app_install_get_md__result;
}

void app_install_release_md(const PebbleProcessMd *md) {
}

static int s_app_db_get_app_entry_for_install_id__result;
static AppDBEntry s_app_db_get_app_entry_for_install_id__entry;
int app_db_get_app_entry_for_install_id(AppInstallId app_id, AppDBEntry *entry) {
  *entry = s_app_db_get_app_entry_for_install_id__entry;
  return s_app_db_get_app_entry_for_install_id__result;
}

bool process_metadata_has_required_features(const PebbleProcessMd *md, uint32_t features) {
  return true;
}

static int s_process_metadata_get_res_bank_num__result;
int process_metadata_get_res_bank_num(const PebbleProcessMd *md) {
  return s_process_metadata_get_res_bank_num__result;
}

// The event is on the stack of whoever puts it: keep a copy to look at afterwards
static int s_fetch_count;
static AppInstallId s_fetch_id;
static AppFetchUIArgs *s_fetch_args;
void app_manager_fetch_app(AppInstallId id, AppFetchUIArgs *fetch_args) {
  s_fetch_count++;
  s_fetch_id = id;
  s_fetch_args = fetch_args;
}

void main_queue_call_after_process(PebbleTask task, pbl_work_call_fn_t fn, void *data) {
  pbl_test_fail("unexpected");
}
void main_queue_reset_process(PebbleTask task) {
  pbl_test_fail("unexpected");
}

PBL_TEST_SETUP(process_manager) {
  s_app_install_get_md__result = nullptr;
  s_watchface_launch_default__callcount = 0;
  s_default_watchface = 1;
  s_watchface_set_default_install_id__fails = false;
  s_app_db_get_app_entry_for_install_id__result = -ENOENT;
  s_app_db_get_app_entry_for_install_id__entry = (AppDBEntry){};
  s_process_metadata_get_res_bank_num__result = 123;
  s_app_manager_launch_new_app__callcount = 0;
  s_app_manager_launch_new_app__config = (typeof(s_app_manager_launch_new_app__config)){};
  s_fetch_count = 0;
  s_fetch_id = INSTALL_ID_INVALID;
  s_fetch_args = nullptr;
  s_pbl_msgq_get__interrupted_count = 0;
  s_pbl_msgq_get__call = (struct pbl_task_call){};
  stub_pebble_tasks_set_current(PebbleTask_Main);
}

PBL_TEST(process_manager, check_SDK_compatible) {
  for (uint32_t i = 0; i < PBL_ARRAY_SIZE(s_test_cases); i++) {
    // skipping 0, since it's INSTALL_ID_INVALID
    pbl_test_assert_eq((bool)(process_manager_check_SDK_compatible(i + 1)),
                       (bool)(s_test_cases[i].should_pass));
  }
}

static const Uuid s_uuid_a = {0x9c, 0x40, 0xa7, 0x79, 0x00, 0x11, 0x22, 0x33,
                              0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb};
static const Uuid s_uuid_b = {0x49, 0x82, 0x77, 0x22, 0x00, 0x11, 0x22, 0x33,
                              0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb};

//! The app cache is keyed on the install ID alone and IDs get recycled, so a cache entry orphaned
//! by a previous install leaves a stale binary at that ID. Launching must notice and refetch
//! rather than silently running the wrong app.
PBL_TEST(process_manager, stale_cache_entry_is_refetched) {
  static PebbleProcessMdFlash s_stale_md = {.common = {.uuid = {}}};
  s_stale_md.common.uuid = s_uuid_b;
  s_app_install_get_md__result = (PebbleProcessMd *)&s_stale_md;

  // app_db says install ID 1 should be uuid A, but the cached binary is uuid B
  s_app_db_get_app_entry_for_install_id__entry.uuid = s_uuid_a;
  s_app_db_get_app_entry_for_install_id__result = 0;

  process_manager_launch_process(&(ProcessLaunchConfig){.id = 1});

  pbl_test_assert_eq(s_fetch_count, 1);
  pbl_test_assert_eq(s_fetch_id, 1);
  pbl_test_assert_eq(s_app_manager_launch_new_app__callcount, 0);
}

PBL_TEST(process_manager, matching_cache_entry_launches) {
  static PebbleProcessMdFlash s_good_md = {.common = {.uuid = {}}};
  s_good_md.common.uuid = s_uuid_a;
  s_app_install_get_md__result = (PebbleProcessMd *)&s_good_md;

  s_app_db_get_app_entry_for_install_id__entry.uuid = s_uuid_a;
  s_app_db_get_app_entry_for_install_id__result = 0;

  process_manager_launch_process(&(ProcessLaunchConfig){.id = 1});

  pbl_test_assert_eq(s_fetch_count, 0);
  pbl_test_assert_eq(s_app_manager_launch_new_app__callcount, 1);
}

//! A requested forced close has to reach the app manager, or it's treated as a crash
PBL_TEST(process_manager, requested_kill_reaches_the_app_manager) {
  static PebbleProcessMdFlash s_good_md = {.common = {.uuid = {}}};
  s_good_md.common.uuid = s_uuid_a;
  s_app_install_get_md__result = (PebbleProcessMd *)&s_good_md;
  s_app_db_get_app_entry_for_install_id__entry.uuid = s_uuid_a;
  s_app_db_get_app_entry_for_install_id__result = 0;

  process_manager_launch_process(
      &(ProcessLaunchConfig){.id = 1, .forcefully = true, .kill_requested = true});

  pbl_test_assert_eq(s_app_manager_launch_new_app__callcount, 1);
  pbl_test_assert(s_app_manager_launch_new_app__config.forcefully);
  pbl_test_assert(s_app_manager_launch_new_app__config.kill_requested);
}

//! An app that isn't cached yet goes through the fetch UI, so the request has to survive it
PBL_TEST(process_manager, requested_kill_survives_a_fetch) {
  static PebbleProcessMdFlash s_stale_md = {.common = {.uuid = {}}};
  s_stale_md.common.uuid = s_uuid_b;
  s_app_install_get_md__result = (PebbleProcessMd *)&s_stale_md;
  s_app_db_get_app_entry_for_install_id__entry.uuid = s_uuid_a;
  s_app_db_get_app_entry_for_install_id__result = 0;

  process_manager_launch_process(
      &(ProcessLaunchConfig){.id = 1, .forcefully = true, .kill_requested = true});

  pbl_test_assert_eq(s_fetch_count, 1);
  const AppFetchUIArgs *fetch_args = s_fetch_args;
  pbl_test_assert(fetch_args != nullptr);
  pbl_test_assert(fetch_args->forcefully);
  pbl_test_assert(fetch_args->kill_requested);
}

static void prv_call(void *data) {
}

//! A forced close's suspend and resume ends the wait with -EINTR and no call, so it waits again.
//! Runs as the worker, the context the stubs provide. The app waits on the same syscall.
PBL_TEST(process_manager, get_call_waits_again_after_an_interrupted_wait) {
  stub_pebble_tasks_set_current(PebbleTask_Worker);
  s_pbl_msgq_get__interrupted_count = 1;
  s_pbl_msgq_get__call = (struct pbl_task_call){.fn = prv_call};
  struct pbl_task_call call = {};

  sys_process_get_call(&call);

  pbl_test_assert(call.fn == prv_call);
}

PBL_TEST(process_manager, range_in_region) {
  const PebbleTask t = PebbleTask_App;
  char *lower = &__APP_RAM__[64];
  char *end = __APP_RAM_end__;

  pbl_test_assert(process_manager_is_range_in_region(t, lower, 16, lower));
  pbl_test_assert(process_manager_is_range_in_region(t, end - 16, 16, lower));
  pbl_test_assert(process_manager_is_range_in_region(t, lower, end - lower, lower));
  pbl_test_assert(process_manager_is_range_in_region(t, end, 0, lower));

  pbl_test_assert(!process_manager_is_range_in_region(t, lower - 1, 16, lower));
  pbl_test_assert(!process_manager_is_range_in_region(t, end - 16, 17, lower));
  pbl_test_assert(!process_manager_is_range_in_region(t, end, 1, lower));
  pbl_test_assert(!process_manager_is_range_in_region(t, nullptr, 0, lower));
}

PBL_TEST(process_manager, range_in_region_rejects_wrapping_sizes) {
  const PebbleTask t = PebbleTask_App;
  char *lower = &__APP_RAM__[64];
  char *buf = &__APP_RAM__[256];

  // buf + num_bytes wraps around to an address inside the region.
  pbl_test_assert(!process_manager_is_range_in_region(t, buf, SIZE_MAX - 15, lower));
  pbl_test_assert(!process_manager_is_range_in_region(t, buf, SIZE_MAX, lower));
}

PBL_TEST(process_manager, region_bytes_from) {
  const PebbleTask t = PebbleTask_App;
  char *lower = &__APP_RAM__[64];
  char *end = __APP_RAM_end__;

  pbl_test_assert_eq(process_manager_region_bytes_from(t, lower, lower), end - lower);
  pbl_test_assert_eq(process_manager_region_bytes_from(t, end - 1, lower), 1);
  pbl_test_assert_eq(process_manager_region_bytes_from(t, end, lower), 0);
  pbl_test_assert_eq(process_manager_region_bytes_from(t, end + 1, lower), 0);
  pbl_test_assert_eq(process_manager_region_bytes_from(t, lower - 1, lower), 0);
  pbl_test_assert_eq(process_manager_region_bytes_from(t, nullptr, lower), 0);
}

//! A cached watchface the firmware refuses, as one of another ABI, has no metadata. It must not
//! stay the default, or leaving the launcher goes nowhere.
PBL_TEST(process_manager, watchface_that_cannot_be_read_is_not_the_default) {
  process_manager_launch_process(&(ProcessLaunchConfig){.id = 1});

  pbl_test_assert_eq(s_app_manager_launch_new_app__callcount, 0);
  pbl_test_assert_eq(s_default_watchface, INSTALL_ID_INVALID);
  pbl_test_assert_eq(s_watchface_launch_default__callcount, 1);
}

//! Another that cannot be read, on the way to becoming the default, leaves the one that works
PBL_TEST(process_manager, app_that_cannot_be_read_leaves_the_default) {
  s_default_watchface = 2;

  process_manager_launch_process(&(ProcessLaunchConfig){.id = 1});

  pbl_test_assert_eq(s_app_manager_launch_new_app__callcount, 0);
  pbl_test_assert_eq(s_default_watchface, 2);
  pbl_test_assert_eq(s_watchface_launch_default__callcount, 0);
}

//! Launching it again would not end
PBL_TEST(process_manager, default_that_cannot_be_changed_is_not_launched_again) {
  s_watchface_set_default_install_id__fails = true;

  process_manager_launch_process(&(ProcessLaunchConfig){.id = 1});

  pbl_test_assert_eq(s_watchface_launch_default__callcount, 0);
}
