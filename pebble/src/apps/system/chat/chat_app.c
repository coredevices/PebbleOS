/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pebble/services/blob_db/chat_db.h>

#include "chat_app.h"
#include "chat_ds.h"

void chat_ui_main(void);

// chat_ui.c is an SDK app's code: it expects its statics to start from their initial values on
// every launch, as an app's do when loaded. The linker script gathers its .data and .bss so they
// can be reset here.
extern uint8_t __chat_ui_data_start[], __chat_ui_data_end[], __chat_ui_data_load[];
extern uint8_t __chat_ui_bss_start[], __chat_ui_bss_end[];

static void prv_reset_ui_statics(void) {
  memcpy(__chat_ui_data_start, __chat_ui_data_load, __chat_ui_data_end - __chat_ui_data_start);
  memset(__chat_ui_bss_start, 0, __chat_ui_bss_end - __chat_ui_bss_start);
}

bool chat_app_is_supported(void) {
  const uint8_t key = CHAT_DB_KIND_META;
  return chat_db_get_len(&key, sizeof(key)) > 0;
}

void chat_app_main(void) {
  prv_reset_ui_statics();
  chat_ds_init();
  chat_ui_main();
  chat_ds_deinit();
}
