/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/util/bits.h>
#include <pbl/util/build_id.h>
#include <pbl/util/uuid.h>

#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/platform.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/resource/resource.h>

typedef void (*PebbleMain)(void);

typedef enum {
  ProcessVisibilityShown = 0,
  ProcessVisibilityHidden = 1,
  ProcessVisibilityShownOnCommunication = 2,
  ProcessVisibilityQuickLaunch = 3,
} ProcessVisibility;

typedef enum {
  ProcessTypeApp = 0,
  ProcessTypeWatchface = 1,
  ProcessTypeWorker = 2,
} ProcessType;

typedef enum ProcessAppRunLevel {
  ProcessAppRunLevelNormal = 0,
  ProcessAppRunLevelSystem = 1,
  ProcessAppRunLevelCritical = 2
} ProcessAppRunLevel;

typedef enum {
  ProcessStorageBuiltin = 0,
  ProcessStorageFlash = 1,
  ProcessStorageResource = 2
} ProcessStorage;

typedef enum {
  ProcessAppSDKType_System,
  ProcessAppSDKType_Legacy2x,
  ProcessAppSDKType_Legacy3x,
  ProcessAppSDKType_4x
} ProcessAppSDKType;

//! This structure is used internally to describe the process. This struct here is actually a
//! polymorphic base class, and can be casted to either \ref PebbleProcessMdSystem or \ref
//! PebbleProcessMdFlash depending on the value of @c process_storage. Clients shouldn't do this
//! casting themselves though, and instead should use the process_metadata_get_* functions to safely
//! retrieve values from this struct.
typedef struct PebbleProcessMd {
  Uuid uuid;

  //! The address of the main function of the process. This will be inside the firmware for firmware
  //! processes and will be inside the process's RAM region for 3rd party processes.
  PebbleMain main_func;

  //! The type of process
  ProcessType process_type;

  // Flags
  ProcessVisibility visibility;

  //! Where is the process stored?
  ProcessStorage process_storage;

  //! Can this process call kernel functionality directly or does it need to go through syscalls?
  bool is_unprivileged;

  //! Allow Javascript applications to access this process
  bool allow_js;

  //! This process has a sister worker process in flash.
  bool has_worker;

  //! Process is allowed to call Moddable APIs
  bool is_moddable_app;

  //! Deprecated: Process was built as a RockyJS app (no longer supported)
  bool is_rocky_app;

  //! Bits of the sdk_platform as they were stored in the binary, or 0 if undefined
  uint16_t stored_sdk_platform;
} PebbleProcessMd;

//! App metadata for apps that are built into the firmware.
typedef struct PebbleProcessMdSystem {
  PebbleProcessMd common;

  const char *name;

  uint32_t icon_resource_id;

  //! The level at which the process runs. Any processes that try to start but they have a lower
  //! level than what's set using the \ref app_manager_set_minimum_run_level() function will not be
  //! launched.
  ProcessAppRunLevel run_level;
} PebbleProcessMdSystem;

//! Metadata for processes that are dynamically loaded from flash.
typedef struct PebbleProcessMdFlash {
  PebbleProcessMd common;

  char name[PROCESS_NAME_BYTES];

  //! Size in bytes of the app region that is occupied when this app is loaded
  //! Used when sizing the app heap. For first-party apps, this value will
  //! always be zero.
  uint32_t size_bytes;

  //! The version specified by the author for this process
  Version process_version;
  //! The version of the SDK this process was created with.
  Version sdk_version;

  //! The bank this process will get it's code and data from. This field is only valid if the
  //! @c process_storage is ProcessStorageFlash
  uint32_t code_bank_num;

  //! The bank this app will get its resources from
  ResAppNum res_bank_num;

  //! A version we can use to verify the resources in the resource bank on the filesystem are valid
  ResourceVersion res_version;

  //! Build id of the application
  uint8_t build_id[BUILD_ID_EXPECTED_LEN];

  //! What the platform the process was built for is like; version 0 if its binary does not say
  PebblePlatformInfo platform_info;
} PebbleProcessMdFlash;

//! Metadata for processes that are dynamically loaded from a system resource.
typedef struct {
  PebbleProcessMd common;

  char name[PROCESS_NAME_BYTES];

  //! Size in bytes of the app region that is occupied when this app is loaded
  //! Used when sizing the app heap.
  uint32_t size_bytes;

  //! The resource number of the app binary
  uint32_t bin_resource_id;

} PebbleProcessMdResource;

// Declared here rather than in pebble_process_info.h, which also ships in the app SDK

//! @param info The process header
//! @return The size of the binary in flash, including the header but not the reloc table
uint32_t process_info_get_load_size(const PebbleProcessInfo *info);

//! @param info The process header
//! @return The memory the process uses once loaded (.text + .data + .bss)
uint32_t process_info_get_virtual_size(const PebbleProcessInfo *info);

const char *process_metadata_get_name(const PebbleProcessMd *md);
uint32_t process_metadata_get_size_bytes(const PebbleProcessMd *md);
Version process_metadata_get_sdk_version(const PebbleProcessMd *md);
ProcessAppRunLevel process_metadata_get_run_level(const PebbleProcessMd *md);
int process_metadata_get_code_bank_num(const PebbleProcessMd *md);
int process_metadata_get_res_bank_num(const PebbleProcessMd *md);
ResourceVersion process_metadata_get_res_version(const PebbleProcessMd *md);
const uint8_t *process_metadata_get_build_id(const PebbleProcessMd *md);

//! @param[out] md
//! @param flash_header The process info header read from flash
//! @param process_bank_num The flash bank the process binary is stored in
//! @param task The task the process will run as
//! @param build_id_buffer Optional buffer holding the build id to copy, may be NULL
//! @param platform_info What the platform the process was built for is like, as read with the
//! header, may be NULL
void process_metadata_init_with_flash_header(PebbleProcessMdFlash *md,
                                             const PebbleProcessInfo *flash_header,
                                             int process_bank_num, PebbleTask task,
                                             uint8_t *build_id_buffer,
                                             const PebblePlatformInfo *platform_info);

//! @param[out] md
//! @param info The process info header
//! @param bin_resource_id The resource id of the process binary
//! @param task The task the process will run as
void process_metadata_init_with_resource_header(PebbleProcessMdResource *md,
                                                const PebbleProcessInfo *info, int bin_resource_id,
                                                PebbleTask task);

ProcessVisibility process_metadata_flags_visibility(PebbleProcessInfoFlags flags);

ProcessType process_metadata_flags_process_type(PebbleProcessInfoFlags flags, PebbleTask task);

bool process_metadata_flags_allow_js(PebbleProcessInfoFlags flags);

bool process_metadata_flags_has_worker(PebbleProcessInfoFlags flags);

bool process_metadata_flags_moddable_app(PebbleProcessInfoFlags flags);

bool process_metadata_flags_rocky_app(PebbleProcessInfoFlags flags);

uint16_t process_metadata_flags_stored_sdk_platform(PebbleProcessInfoFlags flags);

ProcessAppSDKType process_metadata_get_app_sdk_type(const PebbleProcessMd *md);

PlatformType process_metadata_get_app_sdk_platform(const PebbleProcessMd *md);

//! The values of PebblePlatformInfo. They are here rather than beside the struct because that
//! header is also the SDK's, which has no PBL_BIT().
typedef enum {
  PLATFORM_ABI_ARMV7M = 1, //!< Cortex-M3 Thumb, soft float
  //! An ABI that is still experimental and has no number yet, which no watch runs
  PLATFORM_ABI_UNASSIGNED = 0xff,
} PebblePlatformAbi;

//! The ABI of the apps this firmware runs. The experimental rv32imc has no number, and only
//! firmware made to test it runs it.
#ifdef CONFIG_APP_SDK_RV32IMC
#define PROCESS_PLATFORM_ABI PLATFORM_ABI_UNASSIGNED
#else
#define PROCESS_PLATFORM_ABI PLATFORM_ABI_ARMV7M
#endif

//! A reader takes a shape it does not know as one it cannot show.
typedef enum {
  PLATFORM_DISPLAY_SHAPE_RECT = 0,
  PLATFORM_DISPLAY_SHAPE_ROUND = 1,
  //! Of a flexible process built for both, which asks with platform_display_is_round()
  PLATFORM_DISPLAY_SHAPE_ANY = 2,
} PebblePlatformDisplayShape;

//! Values of PebblePlatformInfo.display_color_depth
//! Of a flexible process built for both, which asks with platform_display_is_color()
#define PLATFORM_DISPLAY_COLOR_DEPTH_ANY       0
#define PLATFORM_DISPLAY_COLOR_DEPTH_BW        1
#define PLATFORM_DISPLAY_COLOR_DEPTH_64_COLORS 6

// In the order of FEATURES in pebble/tools/pebble_sdk_platform.py. A reader ignores the bits it
// does not know.
typedef enum {
  PLATFORM_FEATURE_MICROPHONE = PBL_BIT(0),
  PLATFORM_FEATURE_SMARTSTRAP = PBL_BIT(1),
  PLATFORM_FEATURE_SMARTSTRAP_POWER = PBL_BIT(2),
  PLATFORM_FEATURE_HEALTH = PBL_BIT(3),
  PLATFORM_FEATURE_COMPASS = PBL_BIT(4),
  PLATFORM_FEATURE_TOUCH = PBL_BIT(5),
  PLATFORM_FEATURE_RGB_BACKLIGHT = PBL_BIT(6),
  PLATFORM_FEATURE_SPEAKER = PBL_BIT(7),
  PLATFORM_FEATURE_BAROMETER = PBL_BIT(8),
} PebblePlatformFeature;

//! The size of the framebuffer an app draws to: that of the display it was built for when ours
//! can show it, which is one of the same shape and no smaller, else that of our display.
GSize process_metadata_get_app_framebuffer_size(const PebbleProcessMd *md);

//! What the platform the process was built for is like, as its binary says.
//! @return NULL if the binary does not say: system apps, and apps of SDKs that predate the record
const PebblePlatformInfo *process_metadata_get_platform_info(const PebbleProcessMd *md);

//! Whether resources of this version are ones the process was built with. They are the one pack
//! it was built with, or any pack of its set if it has one.
bool process_metadata_resources_match(const PebbleProcessMd *md, const ResourceVersion *version);

//! Whether a watch with these features, a bitwise OR of PebblePlatformFeature, has all a process
//! cannot run without. Only a flexible binary says what it requires.
bool process_metadata_has_required_features(const PebbleProcessMd *md, uint32_t features);
