/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "mfg_hrm_ctr_leakage_obelix.h"

#include "mfg_test_result.h"

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/drivers/sensor.h>
#include <pbl/drivers/sensor/ppg/gh3x2x.h>
#include <pbl/drivers/sensor/ppg/gh3x2x_regs.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>
#include <pbl/util/units.h>

#include <pebble/applib/app.h>
#include <pebble/applib/app_malloc.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/graphics/ui/text_layer.h>
#include <pebble/graphics/ui/window.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_state/app_state/app_state.h>
#include <pebble/ui/app_window_stack.h>

#define STATUS_STRING_LEN  32
#define CTR_STRING_LEN     128
#define LEAKAGE_STRING_LEN 128
#define RESULT_DISPLAY_MS  1000
#define POLL_MS            100

#define TEST_RATE_HZ      25U
#define TEST_DROP_PERIODS 30U
#define TEST_PERIODS      80U
#define TEST_LED_UA       20000U
#define CTR_FIRST_IDX     0U
#define LEAKAGE_FIRST_IDX 2U
#define TEST_RX_MASK      0x3U
#define TEST_NUM_RX       2U
#define TEST_LATENCY_US   1000000
#define PICO_EXP          12

/* Results are photocurrent per LED current, in nA/mA, scaled by 100. */
#define RESULT_SCALE 100
#define PA_PER_NA    1000
#define UA_PER_MA    1000

enum {
  CH_GREEN,
  CH_IR,
  CH_RED,
  CH_NUM_LEDS,
};

#define NUM_CHANNELS (CH_NUM_LEDS * TEST_NUM_RX)

/* Indexed green rx0/rx1, IR rx0/rx1, red rx0/rx1. */
static const int32_t s_ctr_min[NUM_CHANNELS] = {42300, 44100, 33900, 33600, 56400, 59700};
static const int32_t s_leakage_max[NUM_CHANNELS] = {187, 240, 1020, 980, 700, 960};

/* Slots 0-2 measure CTR at 10 kOhm; slots 3-5 leakage, at the 100 kOhm reset gain. */
static const struct pbl_gh3x2x_reg s_test_regs[] = {
  {GH3X2X_CTRL, 0x0610},
  {GH3X2X_SAMPLE_RATE, 0x001F},
  {GH3X2X_FIFO_WATERMARK, 0x00A0},
  {GH3X2X_WAKEUP_TIMER, 0x000D},
  {GH3X2X_SLOT_SEQ(0), 0x0100},
  {GH3X2X_SLOT_SEQ(2), 0x0302},
  {GH3X2X_SLOT_SEQ(4), 0x0504},
  {GH3X2X_SLOT_SEQ(6), 0x0806},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL3), 0x0C15},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL4), 0x4400},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL10), 0x0019},
  {GH3X2X_SLOT_REG(0, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL3), 0x0C15},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL4), 0x4400},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL10), 0x0219},
  {GH3X2X_SLOT_REG(1, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL3), 0x0C15},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL4), 0x4400},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL10), 0x0400},
  {GH3X2X_SLOT_REG(2, GH3X2X_SLOT_CTRL11), 0x0219},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL3), 0x0C15},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL10), 0x0019},
  {GH3X2X_SLOT_REG(3, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL3), 0x0C15},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL10), 0x0219},
  {GH3X2X_SLOT_REG(4, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL3), 0x0C15},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL10), 0x0400},
  {GH3X2X_SLOT_REG(5, GH3X2X_SLOT_CTRL11), 0x0219},
  {GH3X2X_SLOT_REG(6, GH3X2X_SLOT_CTRL0), 0x274C},
  {GH3X2X_SLOT_REG(6, GH3X2X_SLOT_CTRL2), 0x0000},
  {GH3X2X_SLOT_REG(6, GH3X2X_SLOT_CTRL3), 0x0006},
  {GH3X2X_SLOT_REG(6, GH3X2X_SLOT_CTRL5), 0x000A},
  {GH3X2X_SLOT_REG(6, GH3X2X_SLOT_CTRL10), 0x0400},
  {GH3X2X_SLOT_REG(6, GH3X2X_SLOT_CTRL11), 0x0400},
  {GH3X2X_SLOT_TIMER(0), 0x0223},
  {GH3X2X_SLOT_TIMER(1), 0x0223},
  {GH3X2X_SLOT_TIMER(2), 0x0223},
  {GH3X2X_SLOT_TIMER(3), 0x0223},
  {GH3X2X_SLOT_TIMER(4), 0x0223},
  {GH3X2X_SLOT_TIMER(5), 0x0223},
  {GH3X2X_SLOT_TIMER(6), 0x01AF},
  {GH3X2X_AFE_CTRL0, 0x0120},
  {GH3X2X_AFE_CTRL4, 0x0551},
  {GH3X2X_INT_CR2, 0x4F60},
  {GH3X2X_INT_PWR, 0x000A},
  {GH3X2X_OSC32K_TEMP, 0x0008},
  {GH3X2X_LED_FS, 0x0233},
  {GH3X2X_ECG_IA_AD0, 0x0400},
  {GH3X2X_ECG_IA_AD2, 0x2310},
  {GH3X2X_EFUSE_CTRL, 0x0000},
};

/* Indexed as the results: green, IR, red. */
static const uint8_t s_test_mods[CH_NUM_LEDS] = {
  PBL_SENSOR_MOD_LIGHT_GREEN,
  PBL_SENSOR_MOD_LIGHT_IR,
  PBL_SENSOR_MOD_LIGHT_RED,
};

static const struct pbl_gh3x2x_slot s_test_slots[] = {
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN, CTR_FIRST_IDX, 0U, TEST_RX_MASK},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_IR, CTR_FIRST_IDX, 0U, TEST_RX_MASK},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_RED, CTR_FIRST_IDX, 1U, TEST_RX_MASK},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_GREEN, LEAKAGE_FIRST_IDX, 0U, TEST_RX_MASK},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_IR, LEAKAGE_FIRST_IDX, 0U, TEST_RX_MASK},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_LIGHT_RED, LEAKAGE_FIRST_IDX, 1U, TEST_RX_MASK},
  {PBL_SENSOR_INTENSITY, PBL_SENSOR_MOD_NONE, 0U, PBL_GH3X2X_NO_LED, TEST_RX_MASK},
};

static const struct pbl_gh3x2x_setup s_test_setup = {
  .regs = s_test_regs,
  .num_regs = PBL_ARRAY_SIZE(s_test_regs),
  .slots = s_test_slots,
  .num_slots = PBL_ARRAY_SIZE(s_test_slots),
};

typedef enum {
  TestMode_None,
  TestMode_CTR,
  TestMode_Leakage,
} HRMTestMode;

static struct {
  struct pbl_mutex lock;
  uint8_t first_idx;
  uint32_t periods;
  int64_t sum[NUM_CHANNELS];
  struct pbl_sensor_chan chans[NUM_CHANNELS];
  bool done;
} s_capture = {.lock = PBL_MUTEX_INITIALIZER};

typedef struct {
  Window window;

  TextLayer title_text_layer;
  TextLayer status_text_layer;
  TextLayer ctr_text_layer;
  TextLayer leak_text_layer;
  char status_string[STATUS_STRING_LEN];
  char ctr_string[CTR_STRING_LEN];
  char leak_string[LEAKAGE_STRING_LEN];
  HRMTestMode test_mode;
  bool capture_pending;
  const char *capture_status;

  bool ctr_received;
  bool leak_received;
  bool ctr_passed;
  bool leak_passed;
  uint64_t result_start_time;
} AppData;

static struct pbl_sensor_chan_spec prv_spec(uint8_t ch) {
  return PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY, s_test_mods[ch / TEST_NUM_RX],
                         s_capture.first_idx + ch % TEST_NUM_RX);
}

static void prv_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                      void *user_data) {
  uint16_t frames = pbl_sensor_num_frames(batch, PBL_SENSOR_INTENSITY);

  pbl_mutex_lock(&s_capture.lock, PBL_FOREVER);

  for (uint8_t ch = 0U; ch < NUM_CHANNELS; ch++) {
    struct pbl_sensor_chan_spec spec = prv_spec(ch);

    for (uint8_t i = 0U; i < batch->num_chans; i++) {
      if (batch->chans[i].type == spec.type && batch->chans[i].mod == spec.mod &&
          batch->chans[i].idx == spec.idx) {
        s_capture.chans[ch] = batch->chans[i];
      }
    }
  }

  for (uint16_t f = 0U; f < frames && !s_capture.done; f++) {
    if (++s_capture.periods > (TEST_DROP_PERIODS + TEST_PERIODS)) {
      s_capture.done = true;
      break;
    }

    if (s_capture.periods <= TEST_DROP_PERIODS) {
      continue;
    }

    for (uint8_t ch = 0U; ch < NUM_CHANNELS; ch++) {
      int32_t raw;

      if (pbl_sensor_decode_raw(batch, prv_spec(ch), f, 1U, &raw) == 1) {
        s_capture.sum[ch] += raw;
      }
    }
  }

  pbl_mutex_unlock(&s_capture.lock);
}

static const struct pbl_sensor_listener s_listener = {.batch = prv_batch};

static bool s_test_setup_loaded;

static int prv_set_streaming(int32_t mhz, int32_t latency_us) {
  int ret;

  ret = pbl_sensor_attr_set(PPG, PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY),
                            PBL_SENSOR_ATTR_SAMPLING_FREQUENCY, &mhz);
  if (ret != 0) {
    return ret;
  }

  return pbl_sensor_attr_set(PPG, PBL_SENSOR_SPEC(PBL_SENSOR_INTENSITY),
                             PBL_SENSOR_ATTR_REPORT_LATENCY, &latency_us);
}

/* Samples the channels of one measurement alone. */
static int prv_enable_channels(uint8_t first_idx) {
  int ret;

  for (uint8_t slot = 0U; slot < PBL_ARRAY_SIZE(s_test_slots); slot++) {
    const struct pbl_gh3x2x_slot *s = &s_test_slots[slot];

    for (uint8_t rx = 0U; rx < TEST_NUM_RX; rx++) {
      int32_t on =
          s->type == PBL_SENSOR_INTENSITY && s->mod != PBL_SENSOR_MOD_NONE && s->idx == first_idx;

      ret = pbl_sensor_attr_set(PPG, PBL_SENSOR_SPEC(s->type, s->mod, s->idx + rx),
                                PBL_SENSOR_ATTR_ENABLE, &on);
      if (ret != 0) {
        return ret;
      }
    }
  }

  return 0;
}

static int prv_start_capture(uint8_t first_idx) {
  int ret;

  ret = prv_set_streaming(0, PBL_SENSOR_LATENCY_NONE);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_gh3x2x_load_setup(PPG, &s_test_setup);
  if (ret != 0) {
    return ret;
  }

  s_test_setup_loaded = true;

  pbl_mutex_lock(&s_capture.lock, PBL_FOREVER);
  memset(s_capture.sum, 0, sizeof(s_capture.sum));
  memset(s_capture.chans, 0, sizeof(s_capture.chans));
  s_capture.first_idx = first_idx;
  s_capture.periods = 0U;
  s_capture.done = false;
  pbl_mutex_unlock(&s_capture.lock);

  ret = prv_enable_channels(first_idx);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_sensor_set_listener(PPG, &s_listener);
  if (ret != 0) {
    return ret;
  }

  return prv_set_streaming((int32_t)(TEST_RATE_HZ * 1000U), TEST_LATENCY_US);
}

static void prv_stop_capture(void) {
  (void)prv_set_streaming(0, PBL_SENSOR_LATENCY_NONE);
  (void)pbl_sensor_set_listener(PPG, nullptr);

  if (s_test_setup_loaded) {
    s_test_setup_loaded = false;
    (void)pbl_gh3x2x_load_setup(PPG, nullptr);
  }
}

/* Photocurrent of a sample value, in pA, with the scale of its channel. */
static int64_t prv_value_to_pa(const struct pbl_sensor_chan *chan, int32_t value) {
  int64_t v = (int64_t)value * chan->scale_num;
  int exp;

  if (chan->scale_den == 0) {
    return 0;
  }

  for (exp = chan->scale_exp + PICO_EXP; exp > 0; exp--) {
    v *= 10;
  }
  for (; exp < 0; exp++) {
    v /= 10;
  }

  return v / chan->scale_den;
}

static bool prv_take_results(int32_t *results) {
  bool done;

  pbl_mutex_lock(&s_capture.lock, PBL_FOREVER);
  done = s_capture.done;
  if (done) {
    for (uint8_t i = 0U; i < NUM_CHANNELS; i++) {
      int32_t mean = (int32_t)(s_capture.sum[i] / (int64_t)TEST_PERIODS);
      int64_t pa = prv_value_to_pa(&s_capture.chans[i], mean);

      results[i] = (int32_t)((pa * RESULT_SCALE * UA_PER_MA) / (PA_PER_NA * TEST_LED_UA));
    }
  }
  pbl_mutex_unlock(&s_capture.lock);

  return done;
}

static void prv_format(char *buf, size_t len, const char *name, bool passed,
                       const int32_t *results) {
  int32_t whole[NUM_CHANNELS];
  int32_t frac[NUM_CHANNELS];

  for (uint8_t i = 0U; i < NUM_CHANNELS; i++) {
    whole[i] = results[i] / RESULT_SCALE;
    frac[i] = PBL_ABS(results[i] % RESULT_SCALE);
  }

  snprintf(buf, len,
           "%s:(%s)\n%4" PRId32 ".%02" PRId32 " %4" PRId32 ".%02" PRId32 " %4" PRId32 ".%02" PRId32
           "\n%4" PRId32 ".%02" PRId32 " %4" PRId32 ".%02" PRId32 " %4" PRId32 ".%02" PRId32,
           name, passed ? "PASS" : "FAILED", whole[0], frac[0], whole[2], frac[2], whole[4],
           frac[4], whole[1], frac[1], whole[3], frac[3], whole[5], frac[5]);
}

static bool prv_ctr_passed(const int32_t *results) {
  for (uint8_t i = 0U; i < NUM_CHANNELS; i++) {
    if (results[i] < s_ctr_min[i]) {
      return false;
    }
  }

  return true;
}

static bool prv_leakage_passed(const int32_t *results) {
  for (uint8_t i = 0U; i < NUM_CHANNELS; i++) {
    if (results[i] > s_leakage_max[i]) {
      return false;
    }
  }

  return true;
}

static void prv_check_capture(AppData *app_data) {
  int32_t results[NUM_CHANNELS];

  if (!prv_take_results(results)) {
    return;
  }

  prv_stop_capture();

  if (app_data->test_mode == TestMode_CTR) {
    app_data->ctr_received = true;
    app_data->ctr_passed = prv_ctr_passed(results);
    prv_format(app_data->ctr_string, CTR_STRING_LEN, "CTR", app_data->ctr_passed, results);
    PBL_LOG_DBG("%s", app_data->ctr_string);
  } else {
    app_data->leak_received = true;
    app_data->leak_passed = prv_leakage_passed(results);
    prv_format(app_data->leak_string, LEAKAGE_STRING_LEN, "Leak", app_data->leak_passed, results);
    PBL_LOG_DBG("%s", app_data->leak_string);
  }

  app_data->test_mode = TestMode_None;

  if (app_data->ctr_received && app_data->leak_received && (app_data->result_start_time == 0)) {
    bool passed = app_data->ctr_passed && app_data->leak_passed;

    mfg_test_result_report(MfgTestId_HrmCtrLeakage, passed, 0);
    snprintf(app_data->status_string, STATUS_STRING_LEN, passed ? "PASS" : "FAIL");
    app_data->result_start_time = pbl_uptime_ticks();
  }
}

static void prv_begin_capture(AppData *app_data) {
  int ret;

  app_data->capture_pending = false;

  ret =
      prv_start_capture((app_data->test_mode == TestMode_CTR) ? CTR_FIRST_IDX : LEAKAGE_FIRST_IDX);
  if (ret != 0) {
    prv_stop_capture();
    app_data->test_mode = TestMode_None;
    snprintf(app_data->status_string, STATUS_STRING_LEN, "Sensor error %d", ret);
    return;
  }

  snprintf(app_data->status_string, STATUS_STRING_LEN, "%s", app_data->capture_status);
}

static void prv_poll_timer_callback(void *cb_data) {
  AppData *data = app_state_get_user_data();

  if (data->capture_pending) {
    prv_begin_capture(data);
  } else if (!data->capture_pending &&
             ((data->test_mode == TestMode_CTR) || (data->test_mode == TestMode_Leakage))) {
    prv_check_capture(data);
  }

  if (data->result_start_time != 0) {
    uint32_t elapsed = (uint32_t)(pbl_uptime_ticks() - data->result_start_time);
    if (elapsed >= RESULT_DISPLAY_MS) {
      app_window_stack_pop(false);
      return;
    }
  }

  layer_mark_dirty(&data->window.layer);
  app_timer_register(POLL_MS, prv_poll_timer_callback, nullptr);
}

static void prv_start_test(AppData *app_data, HRMTestMode mode, const char *status) {
  app_data->test_mode = mode;
  app_data->capture_status = status;
  app_data->capture_pending = true;
  snprintf(app_data->status_string, STATUS_STRING_LEN, "Starting...");
}

static void prv_select_click_handler(ClickRecognizerRef recognizer, void *data) {
  AppData *app_data = app_state_get_user_data();

  if (!app_data->ctr_received) {
    prv_start_test(app_data, TestMode_CTR, "CTR Sampling...");
  } else {
    prv_start_test(app_data, TestMode_Leakage, "Leak Sampling...");
  }

  layer_mark_dirty(&app_data->window.layer);
}

static void prv_config_provider(void *data) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click_handler);
}

static void prv_handle_init(void) {
  AppData *data = app_zalloc(sizeof(*data));
  app_state_set_user_data(data);

  Window *window = &data->window;
  window_init(window, "");
  window_set_fullscreen(window, true);
  window_set_click_config_provider(window, prv_config_provider);

  TextLayer *title = &data->title_text_layer;
  text_layer_init(title, &window->layer.bounds);
  text_layer_set_font(title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(title, GTextAlignmentCenter);
  text_layer_set_text(title, "HRM TEST");
  layer_add_child(&window->layer, &title->layer);

  snprintf(data->status_string, STATUS_STRING_LEN, "Press Sel to Start");

  snprintf(data->ctr_string, CTR_STRING_LEN, "CTR:--");
  snprintf(data->leak_string, LEAKAGE_STRING_LEN, "Leak:--");

  TextLayer *status = &data->status_text_layer;
  text_layer_init(status,
                  &GRect(5, 30, window->layer.bounds.size.w - 5, window->layer.bounds.size.h - 30));
  text_layer_set_font(status, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(status, GTextAlignmentCenter);
  text_layer_set_text(status, data->status_string);
  layer_add_child(&window->layer, &status->layer);

  TextLayer *leak = &data->leak_text_layer;
  text_layer_init(
      leak, &GRect(5, 60, window->layer.bounds.size.w - 5, window->layer.bounds.size.h - 140));
  text_layer_set_font(leak, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(leak, GTextAlignmentCenter);
  text_layer_set_text(leak, data->leak_string);
  layer_add_child(&window->layer, &leak->layer);

  TextLayer *ctr = &data->ctr_text_layer;
  text_layer_init(
      ctr, &GRect(5, 140, window->layer.bounds.size.w - 5, window->layer.bounds.size.h - 60));
  text_layer_set_font(ctr, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(ctr, GTextAlignmentCenter);
  text_layer_set_text(ctr, data->ctr_string);
  layer_add_child(&window->layer, &ctr->layer);

  app_timer_register(POLL_MS, prv_poll_timer_callback, nullptr);
  app_window_stack_push(window, true);
}

static void prv_handle_deinit(void) {
  AppData *data = app_state_get_user_data();

  prv_stop_capture();

  text_layer_deinit(&data->title_text_layer);
  text_layer_deinit(&data->status_text_layer);
  window_deinit(&data->window);
  app_free(data);
}

static void prv_main(void) {
  prv_handle_init();
  app_event_loop();
  prv_handle_deinit();
}

const PebbleProcessMd *mfg_hrm_ctr_leakage_obelix_app_get_info(void) {
  static const PebbleProcessMdSystem s_app_info = {
    .common.main_func = &prv_main,
    .name = "MfgHRMCTRLeakageObelix",
  };
  return (const PebbleProcessMd *)&s_app_info;
}
