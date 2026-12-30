/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <setjmp.h>

#include <apps/normal/system/send_text/send_text.h>
#include <pebble/applib/app.h>
#include <pebble/applib/app_exit_reason.h>
#include <pebble/apps/system/send_text/prefs.h>
#include <pebble/apps/system/timeline/peek_layer.h>
#include <pebble/graphics/ui/window_private.h>
#include <pebble/resource/resource.h>
#include <pebble/services/contacts/contacts.h>
#include <pebble/services/send_text_service.h>
#include <pebble/shell/system_theme.h>
#include <resource/resource_ids.auto.h>

// Fakes and stubs
/////////////////////

#include "../apps/system_apps/timeline/test_timeline_app_includes.h"

static Window *s_window;
static void *s_user_data;
static jmp_buf s_on_screen;

void app_window_stack_push(Window *window, bool animated) {
  s_window = window;
  window_set_on_screen(window, true, true);
}

void app_state_set_user_data(void *data) {
  s_user_data = data;
}

void *app_state_get_user_data(void) {
  return s_user_data;
}

bool send_text_service_is_send_text_supported(void) {
  return true;
}

SerializedSendTextPrefs *watch_app_prefs_get_send_text(void) {
  return nullptr;
}

// Only reached with contacts, which these tests have none of
void app_exit_reason_set(AppExitReason exit_reason) {
}

void clock_copy_time_string(char *buffer, uint8_t size) {
  snprintf(buffer, size, "10:09");
}

Contact *contacts_get_contact_by_uuid(const Uuid *uuid) {
  return nullptr;
}

void contacts_free_contact(Contact *contact) {
}

// The app is only on screen while its event loop runs
void app_event_loop(void) {
  // The peek layer is the window's last child; run its icon animation to the end
  Layer *layer = s_window->layer.first_child;
  while (layer->next_sibling) {
    layer = layer->next_sibling;
  }
  PeekLayer *peek_layer = (PeekLayer *)layer;
  fake_animation_complete(peek_layer->kino_layer.player.animation);
  window_render(s_window, fake_graphics_context_get_context());
  // Skip the app's teardown, which destroys a menu layer it never created without contacts
  longjmp(s_on_screen, 1);
}

// Setup and Teardown
////////////////////////////////////

PBL_TEST_SETUP(send_text_no_contacts) {
  s_window = nullptr;
  system_theme_set_dark_mode(false);
  fake_app_state_init();
  load_system_resources_fixture();
}

PBL_TEST_TEARDOWN(send_text_no_contacts) {
}

// Helpers
////////////////////////////////////

static void prv_launch(void) {
  if (!setjmp(s_on_screen)) {
    send_text_app_get_info()->main_func();
  }
}

// Tests
////////////////////////////////////

PBL_TEST(send_text_no_contacts, add_contacts) {
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}

PBL_TEST(send_text_no_contacts, add_contacts_dark_mode) {
  system_theme_set_dark_mode(true);
  prv_launch();
  FAKE_GRAPHICS_CONTEXT_CHECK_DEST_BITMAP_FILE();
}
