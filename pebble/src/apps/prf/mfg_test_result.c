/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "mfg_test_result.h"

#include <string.h>

#include <pbl/board/partitions.h>

#include <pebble/applib/ui/app_window_stack.h>
#include <pebble/applib/ui/dialogs/confirmation_dialog.h>

#ifdef CONFIG_MFG_RESULTS
#include <pbl/drivers/flash.h>
#include <pbl/kernel/compiler.h>

#endif

#define NUM_MODES 2

static MfgTestResult s_results[NUM_MODES][MfgTestIdCount];
static bool s_result_reported;
static uint8_t s_mode_index;
static MfgTestId s_confirm_test;

#ifdef CONFIG_MFG_RESULTS
// Append-only log of results in the MFG_RESULTS subsector. Each report writes
// one record; the subsector is only erased once the log fills up (compaction).
typedef struct PBL_PACKED {
  uint8_t test_id; // MFG_RESULT_EMPTY marks a free slot
  uint8_t mode_index;
  uint8_t passed;
  uint8_t rsvd;
  uint32_t value;
} MfgResultRecord;

#define MFG_RESULT_EMPTY        0xFF
#define MFG_RESULTS_MAX_RECORDS (PART_MFG_RESULTS_SIZE / sizeof(MfgResultRecord))

static bool s_loaded;
static uint32_t s_record_count;
// Results reported while the log could not be read: newer than any record in it
static bool s_unsaved[NUM_MODES][MfgTestIdCount];

static void prv_write_record(uint32_t index, MfgTestId test, uint8_t mode_index, bool passed,
                             uint32_t value) {
  MfgResultRecord rec = {
    .test_id = test,
    .mode_index = mode_index,
    .passed = passed,
    .rsvd = 0,
    .value = value,
  };
  (void)pbl_flash_partition_write(PART_MFG_RESULTS, index * sizeof(rec), &rec, sizeof(rec));
}

static int prv_load(void) {
  int ret;

  for (uint32_t i = 0; i < MFG_RESULTS_MAX_RECORDS; i++) {
    MfgResultRecord rec;
    ret = pbl_flash_partition_read(PART_MFG_RESULTS, i * sizeof(rec), &rec, sizeof(rec));
    if (ret != 0) {
      return ret;
    }
    if (rec.test_id == MFG_RESULT_EMPTY) {
      break;
    }
    s_record_count = i + 1;
    if (rec.test_id < MfgTestIdCount && rec.mode_index < NUM_MODES &&
        !s_unsaved[rec.mode_index][rec.test_id]) {
      s_results[rec.mode_index][rec.test_id] = (MfgTestResult){
        .ran = true,
        .passed = (rec.passed != 0),
        .value = rec.value,
      };
    }
  }

  return 0;
}

// Without the whole log read, where to append is unknown
static bool prv_ensure_loaded(void) {
  if (!s_loaded) {
    s_loaded = prv_load() == 0;
  }

  return s_loaded;
}

static void prv_append(MfgTestId test, uint8_t mode_index, bool passed, uint32_t value) {
  if (s_record_count >= MFG_RESULTS_MAX_RECORDS) {
    // Log full: erase and rewrite the current state as a compacted log.
    if (pbl_flash_partition_erase(PART_MFG_RESULTS, 0U, PART_MFG_RESULTS_SIZE) != 0) {
      return;
    }
    s_record_count = 0;
    for (uint8_t m = 0; m < NUM_MODES; m++) {
      for (uint8_t t = 0; t < MfgTestIdCount; t++) {
        if (s_results[m][t].ran) {
          prv_write_record(s_record_count++, t, m, s_results[m][t].passed, s_results[m][t].value);
        }
      }
    }
  }

  prv_write_record(s_record_count++, test, mode_index, passed, value);
}
#endif // CONFIG_MFG_RESULTS

void mfg_test_result_set_mode(uint8_t mode) {
  // Map mode bitmask to array index: semi-finished=0, finished=1
  s_mode_index = (mode == MFG_TEST_MODE_FINISHED) ? 1 : 0;
}

void mfg_test_result_report(MfgTestId test, bool passed, uint32_t value) {
  if (test >= MfgTestIdCount) {
    return;
  }

#ifdef CONFIG_MFG_RESULTS
  if (prv_ensure_loaded()) {
    prv_append(test, s_mode_index, passed, value);
  } else {
    s_unsaved[s_mode_index][test] = true;
  }
#endif

  s_results[s_mode_index][test] = (MfgTestResult){
    .ran = true,
    .passed = passed,
    .value = value,
  };
  s_result_reported = true;
}

const MfgTestResult *mfg_test_result_get(MfgTestId test) {
  if (test >= MfgTestIdCount) {
    return nullptr;
  }

#ifdef CONFIG_MFG_RESULTS
  (void)prv_ensure_loaded();
#endif

  return &s_results[s_mode_index][test];
}

bool mfg_test_result_was_reported(void) {
  bool reported = s_result_reported;
  s_result_reported = false;
  return reported;
}

void mfg_test_result_reset(void) {
  memset(s_results, 0, sizeof(s_results));
  s_result_reported = false;

#ifdef CONFIG_MFG_RESULTS
  memset(s_unsaved, 0, sizeof(s_unsaved));
  s_record_count = 0;
  s_loaded = true;
  if (!pbl_flash_partition_is_erased(PART_MFG_RESULTS, 0U, PART_MFG_RESULTS_SIZE) &&
      pbl_flash_partition_erase(PART_MFG_RESULTS, 0U, PART_MFG_RESULTS_SIZE) != 0) {
    // Read the log again before appending to it
    s_loaded = false;
  }
#endif
}

static void prv_confirm_clicked(ClickRecognizerRef recognizer, void *context) {
  confirmation_dialog_pop((ConfirmationDialog *)context);

  bool passed = (click_recognizer_get_button_id(recognizer) == BUTTON_ID_UP);
  mfg_test_result_report(s_confirm_test, passed, 0);
  app_window_stack_pop(false);
}

static void prv_confirm_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_confirm_clicked);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_confirm_clicked);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_confirm_clicked);
}

void mfg_test_result_confirm_push(MfgTestId test, const char *title, const char *text) {
  s_confirm_test = test;

  ConfirmationDialog *confirmation_dialog = confirmation_dialog_create(title);
  dialog_set_text(confirmation_dialog_get_dialog(confirmation_dialog), text);
  confirmation_dialog_set_click_config_provider(confirmation_dialog, prv_confirm_click_config);

  ActionBarLayer *action_bar = confirmation_dialog_get_action_bar(confirmation_dialog);
  action_bar_layer_set_context(action_bar, confirmation_dialog);

  app_confirmation_dialog_push(confirmation_dialog);
}
