/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/syscall.h>
#include <pbl/kernel/time.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/uuid.h>

#include <pebble/applib/app_glance.h>
#include <pebble/process_management/app_install_manager.h>
#include <pebble/process_management/process_manager.h>
#include <pebble/services/app_cache.h>
#include <pebble/services/app_glances/app_glance_service.h>
#include <pebble/services/blob_db/api.h>
#include <pebble/services/blob_db/app_glance_db.h>
#include <pebble/services/time.h>
#include <pebble/syscall/syscall.h>

//! Return true to continue iteration and false to stop it.
typedef bool (*SliceForEachCb)(AppGlanceSliceInternal *slice, void *context);

static void prv_slice_for_each(AppGlance *glance, SliceForEachCb cb, void *context) {
  if (!glance || !cb) {
    return;
  }

  for (unsigned int slice_index = 0;
       slice_index < PBL_MIN(glance->num_slices, APP_GLANCE_DB_MAX_SLICES_PER_GLANCE);
       slice_index++) {
    AppGlanceSliceInternal *current_slice = &glance->slices[slice_index];
    // Stop iterating if the client's callback function returns false
    if (!cb(current_slice, context)) {
      break;
    }
  }
}

typedef struct FindCurrentSliceData {
  time_t current_time;
  AppGlanceSliceInternal *current_slice;
} FindCurrentSliceData;

//! The "current" slice is the slice with an expiration_time closest to the current time while
//! still being after the current time
static bool prv_find_current_glance(AppGlanceSliceInternal *slice, void *context) {
  FindCurrentSliceData *data = context;
  PBL_ASSERTN(data);

  // First check if this slice never expires; the zero value of APP_GLANCE_SLICE_NO_EXPIRATION
  // won't work with the comparisons we perform below
  if (slice->expiration_time == APP_GLANCE_SLICE_NO_EXPIRATION) {
    // We'll only use a never-expiring slice if we haven't set a slice yet
    if (!data->current_slice) {
      data->current_slice = slice;
    }
    // Continue iterating through the slices
    return true;
  }

  const int time_until_slice_expires = slice->expiration_time - data->current_time;

  // Continue iterating through the slices if this slice expires in the past
  if (time_until_slice_expires <= 0) {
    return true;
  }

  // If we don't have a current slice or the current slice we have is a never-expiring slice, we can
  // go ahead and use this slice now but continue iterating to try to find an earlier expiring slice
  // in the list
  if (!data->current_slice ||
      (data->current_slice->expiration_time == APP_GLANCE_SLICE_NO_EXPIRATION)) {
    data->current_slice = slice;
    return true;
  }

  const int time_until_current_slice_expires =
      data->current_slice->expiration_time - data->current_time;

  // If this slice expires earlier than our current slice, use this slice as the new current slice
  if (time_until_slice_expires < time_until_current_slice_expires) {
    data->current_slice = slice;
  }

  // Continue iterating to try to find an earlier slice
  return true;
}

PBL_WIRE_CHANNEL_DEFINE(app_glance_chan);

//////////////////////
// Event handlers
// NOTE: These events are handled on Main (app_glance_service_init called from
// services_normal_init)
//////////////////////

static void prv_blob_db_event_handler(void *data, void *context) {
  struct blob_db_change change;
  if (!blob_db_get_change(data, &change)) {
    return;
  }
  const PebbleBlobDBEvent *blob_db_event = &change.event;
  const BlobDBId blob_db_id = blob_db_event->db_id;

  if (!change.lost && (blob_db_id != BlobDBIdAppGlance)) {
    // We only care about app glance changes
    return;
  }

  pbl_wire_publish(&app_glance_chan, nullptr);
}

#ifdef CONFIG_SERVICE_APP_CACHE
static void prv_handle_app_cache_removed(void *data, void *context) {
  Uuid app_uuid;
  app_install_get_uuid_for_install_id((AppInstallId)(intptr_t)data, &app_uuid);
  app_glance_db_delete_glance(&app_uuid);
}
#endif

//////////////////////
// Public API
//////////////////////

void app_glance_service_init_glance(AppGlance *glance) {
  if (!glance) {
    return;
  }
  *glance = (AppGlance){};
}

void app_glance_service_init(void) {
  static struct pbl_wire_subscriber s_blob_db_subscriber = {
    .chan = &blob_db_chan,
    .fn = prv_blob_db_event_handler,
  };
  pbl_wire_subscribe(&s_blob_db_subscriber);

#ifdef CONFIG_SERVICE_APP_CACHE
  static struct pbl_wire_subscriber s_app_cache_subscriber = {
    .chan = &app_cache_chan,
    .fn = prv_handle_app_cache_removed,
  };
  pbl_wire_subscribe(&s_app_cache_subscriber);
#endif
}

bool app_glance_service_get_current_slice(const Uuid *app_uuid, AppGlanceSliceInternal *slice_out) {
  if (!slice_out) {
    return false;
  }

  bool success;
  // Try to read the app's glance, first checking the cache
  AppGlance *app_glance = pbl_zalloc_check(sizeof(*app_glance));
  const int rv = app_glance_db_read_glance(app_uuid, app_glance);
  if (rv != 0) {
    success = false;
    goto cleanup;
  }

  // Iterate over the slices to find the current slice (which might be NULL if there aren't any
  // slices or if all of the slices have expired)
  FindCurrentSliceData find_current_slice_data = (FindCurrentSliceData){
    .current_time = pbl_realtime(),
  };
  prv_slice_for_each(app_glance, prv_find_current_glance, &find_current_slice_data);
  if (!find_current_slice_data.current_slice) {
    success = false;
    goto cleanup;
  }

  // Copy the current slice data to slice_out
  *slice_out = *find_current_slice_data.current_slice;
  success = true;

cleanup:
  pbl_free(app_glance);

  return success;
}

AppGlance *app_glance_service_copy_glance(const AppGlance *glance) {
  AppGlance *copy = pbl_malloc(sizeof(*copy));
  if (!copy) {
    return nullptr;
  }

  *copy = *glance;
  for (size_t i = 0; i < PBL_ARRAY_SIZE(copy->slices); i++) {
    char *template_string = copy->slices[i].icon_and_subtitle.template_string;
    template_string[sizeof(copy->slices[i].icon_and_subtitle.template_string) - 1] = '\0';
  }
  return copy;
}

int app_glance_service_update(const Uuid *uuid, const AppGlance *glance) {
  int ret = app_glance_db_insert_glance(uuid, glance);
  if (ret < 0) {
    return ret;
  }
  pbl_wire_publish(&app_glance_chan, nullptr);
  return 0;
}

PBL_SYSCALL(bool, sys_app_glance_update, (IN, const Uuid *, uuid),
            (IN_BUF, const AppGlance *, glance, sizeof(*glance))) {
  if (!from_user) {
    return app_glance_service_update(uuid, glance) == 0;
  }

  const PebbleProcessMd *md = sys_process_manager_get_current_process_md();
  if (md == nullptr || !uuid_equal(uuid, &md->uuid)) {
    pbl_syscall_fail();
  }

  AppGlance *copy = app_glance_service_copy_glance(glance);
  if (!copy) {
    return false;
  }
  const bool success = (app_glance_service_update(uuid, copy) == 0);
  pbl_free(copy);
  return success;
}
