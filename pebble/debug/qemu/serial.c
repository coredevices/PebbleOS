/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#ifdef CONFIG_SENSOR_ACCEL_SIM
#include <pbl/drivers/sensor/sim.h>
#endif
#ifdef CONFIG_CHARGER_SIM
#include <pbl/drivers/power/charger/sim.h>

#include <pebble/services/battery/battery_curve.h>
#include <pebble/services/battery/battery_state.h>
#ifdef CONFIG_QEMU
#include <debug/qemu/settings.h>
#endif
#endif
#ifdef CONFIG_AUDIO_SIM_MIC
#include <pbl/drivers/audio/sim.h>
#endif
#ifdef CONFIG_VIBE_SIM
#include <pbl/drivers/vibe/sim.h>
#endif

#include <pbl/board.h>
#include <pbl/drivers/uart.h>
#include <pbl/kernel/assert.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

#include <debug/qemu/serial.h>
#include <debug/qemu/serial_private.h>
#include <kernel/events.h>
#include <kernel/pebble_tasks.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/activity_private.h>
#include <pebble/services/clock.h>
#include <pebble/services/hrm/hrm_manager.h>
#include <popups/timeline/peek.h>
#include <process_management/app_manager.h>
#include <shell/system_theme.h>

PBL_LOG_MODULE_DEFINE(qemu_serial, CONFIG_QEMU_SERIAL_LOG_LEVEL);

#define READY_LOG_DELAY_MS 500U

static void prv_uart_rx(const struct pbl_uart *uart, uint8_t byte, void *arg);

// Our globals
static QemuSerialGlobals s_qemu_state;

#ifdef CONFIG_SENSOR_ACCEL_SIM
// -----------------------------------------------------------------------------------------
// Handle incoming Tap packet data (QemuProtocol_Tap)
static void prv_tap_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolTapHeader *hdr = (QemuProtocolTapHeader *)data;
  if (len != sizeof(*hdr) || hdr->axis > 2U) {
    PBL_LOG_ERR("Invalid packet");
    return;
  }

  PBL_LOG_DBG("Got tap msg: axis: %d, direction: %d", hdr->axis, hdr->direction);
  const struct pbl_sensor_event event = {
    .type = PBL_SENSOR_EVENT_SHAKE,
    .mod = (enum pbl_sensor_mod)(PBL_SENSOR_MOD_X + hdr->axis),
    .direction = (int8_t)hdr->direction,
    .timestamp_us = pbl_uptime_us(),
  };

  pbl_accel_sim_report_event(SIM_ACCEL, &event);
}

// -----------------------------------------------------------------------------------------
// Handle incoming accel packet data (QemuProtocol_Accel)
static void prv_accel_msg_callback(const uint8_t *data, uint32_t len) {
  const QemuProtocolAccelHeader *hdr = (const QemuProtocolAccelHeader *)data;
  struct pbl_accel_sim_sample samples[16];

  if (len < sizeof(*hdr) || len - sizeof(*hdr) != hdr->num_samples * sizeof(AccelRawData)) {
    PBL_LOG_ERR("Invalid packet");
    return;
  }

  PBL_LOG_VERBOSE("Got accel msg from host: num samples: %d", hdr->num_samples);

  // Live senders stream as they sample, so the latest message replaces what is still queued
  pbl_accel_sim_flush(SIM_ACCEL);
  for (size_t i = 0U; i < hdr->num_samples; i += PBL_ARRAY_SIZE(samples)) {
    size_t count = PBL_MIN(PBL_ARRAY_SIZE(samples), hdr->num_samples - i);

    for (size_t j = 0U; j < count; j++) {
      samples[j] = (struct pbl_accel_sim_sample){
        .x = (int16_t)pbl_be16_to_cpu(hdr->samples[i + j].x),
        .y = (int16_t)pbl_be16_to_cpu(hdr->samples[i + j].y),
        .z = (int16_t)pbl_be16_to_cpu(hdr->samples[i + j].z),
      };
    }
    (void)pbl_accel_sim_feed(SIM_ACCEL, samples, count);
  }

  QemuProtocolAccelResponseHeader resp = {
    .avail_space = pbl_cpu_to_be16(PBL_ACCEL_SIM_QUEUE_SIZE),
  };
  qemu_serial_send(QemuProtocol_Accel, (uint8_t *)&resp, sizeof(resp));
}
#endif

// -----------------------------------------------------------------------------------------
// Handle incoming Bluetooth connection packet data (QemuProtocol_BluetoothConnection)
static bool s_app_connected = true;

static void prv_put_comm_session_event(bool is_open, bool is_system) {
  PebbleEvent event = {
    .type = PEBBLE_COMM_SESSION_EVENT,
    .bluetooth.comm_session_event.is_open = is_open,
    .bluetooth.comm_session_event.is_system = is_system,
  };

  event_put(&event);
}

static void prv_bluetooth_connection_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolBluetoothConnectionHeader *hdr = (QemuProtocolBluetoothConnectionHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  PBL_LOG_DBG("Got bluetooth connection msg: connected:%d", hdr->connected);
  const bool connected = (hdr->connected != 0);

  if (connected != s_app_connected && !bt_ctl_is_airplane_mode_on()) {
    // Only tell apps: the session the host has open stays as it is.
    prv_put_comm_session_event(connected, true);
    prv_put_comm_session_event(connected, false);
    s_app_connected = connected;
  }
}

// -----------------------------------------------------------------------------------------
// Handle incoming compass packet data (QemuProtocol_Compass)
static void prv_compass_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolCompassHeader *hdr = (QemuProtocolCompassHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  PBL_LOG_DBG("Got compass msg: magnetic_heading: %" PRId32 ", calib_status:%u",
              pbl_be32_to_cpu(hdr->magnetic_heading), hdr->calib_status);
  PebbleEvent e = {
    .type = PEBBLE_COMPASS_DATA_EVENT,
    .compass_data = {
      .magnetic_heading = pbl_be32_to_cpu(hdr->magnetic_heading),
      .calib_status = hdr->calib_status
    }
  };

  event_put(&e);
}

#ifdef CONFIG_CHARGER_SIM
// -----------------------------------------------------------------------------------------
// Handle incoming battery packet data (QemuProtocol_Battery)
static void prv_battery_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolBatteryHeader *hdr = (QemuProtocolBatteryHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  PBL_LOG_DBG("Got battery msg: pct: %d, charger_connected:%d", hdr->battery_pct,
              hdr->charger_connected);

  pbl_charger_sim_set(
      hdr->battery_pct,
      battery_curve_lookup_voltage_by_percent(hdr->battery_pct, hdr->charger_connected != 0),
      hdr->charger_connected != 0);

  // Make the new values take effect immediately
  battery_state_reset_filter();
  battery_state_handle_connection_event(hdr->charger_connected != 0);
}
#endif

// -----------------------------------------------------------------------------------------
// Handle incoming time format data (QemuProtocol_TimeFormat)
static void prv_time_format_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolTimeFormatHeader *hdr = (QemuProtocolTimeFormatHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  PBL_LOG_DBG("Got time format msg: is 24 hour: %d", hdr->is_24_hour);
  clock_set_24h_style(hdr->is_24_hour);
}

// -----------------------------------------------------------------------------------------
// Handle incoming timeline peek format data (QemuProtocol_TimelinePeek)
static void prv_timeline_peek_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolTimelinePeekHeader *hdr = (QemuProtocolTimelinePeekHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  PBL_LOG_DBG("Got timeline peek msg: enabled: %d", hdr->enabled);
#if !defined(CONFIG_RECOVERY_FW)
  timeline_peek_set_enabled(hdr->enabled);
#endif
}

static void prv_content_size_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolContentSizeHeader *hdr = (QemuProtocolContentSizeHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  PBL_LOG_DBG("Got content size msg: size: %d", hdr->size);
#if !defined(CONFIG_RECOVERY_FW)
  system_theme_set_content_size(hdr->size);

  // Exit out of any currently running app so we force the UI to update to the new content size
  // (must be called from the KernelMain task)
  PBL_ASSERT_TASK(PebbleTask_KernelMain);
  app_manager_close_current_app(true /* gracefully */);
#endif
}

// -----------------------------------------------------------------------------------------
// Handle incoming health metric data (QemuProtocol_HealthMetric)
static void prv_health_metric_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolHealthMetricHeader *hdr = (QemuProtocolHealthMetricHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  const int32_t value = (int32_t)pbl_be32_to_cpu(hdr->value);
  PBL_LOG_DBG("Got health metric msg: metric: %d, value: %" PRId32, hdr->metric, value);

#if !defined(CONFIG_RECOVERY_FW)
  ActivityMetric metric;
  switch (hdr->metric) {
    case QemuHealthMetric_Steps:
      metric = ActivityMetricStepCount;
      break;
    case QemuHealthMetric_ActiveSeconds:
      metric = ActivityMetricActiveSeconds;
      break;
    case QemuHealthMetric_RestingCalories:
      metric = ActivityMetricRestingKCalories;
      break;
    case QemuHealthMetric_ActiveCalories:
      metric = ActivityMetricActiveKCalories;
      break;
    case QemuHealthMetric_DistanceMeters:
      metric = ActivityMetricDistanceMeters;
      break;
    case QemuHealthMetric_SleepTotalSeconds:
      metric = ActivityMetricSleepTotalSeconds;
      break;
    case QemuHealthMetric_SleepRestfulSeconds:
      metric = ActivityMetricSleepRestfulSeconds;
      break;
    default:
      PBL_LOG_WRN("Unknown health metric: %d", hdr->metric);
      return;
  }
  activity_metrics_set_metric_exact(metric, value);
#endif
}

// -----------------------------------------------------------------------------------------
// Handle incoming heart rate data (QemuProtocol_HeartRate)
static void prv_heart_rate_msg_callback(const uint8_t *data, uint32_t len) {
  QemuProtocolHeartRateHeader *hdr = (QemuProtocolHeartRateHeader *)data;
  if (len != sizeof(*hdr)) {
    PBL_LOG_ERR("Invalid packet length");
    return;
  }

  PBL_LOG_DBG("Got heart rate msg: bpm: %d, quality: %d", hdr->bpm, hdr->quality);
#if defined(CONFIG_HRM)
  // The protocol carries a grade, -1 (off wrist) or 0 (worst) to 4 (excellent); map it to a
  // representative algorithm confidence.
  static const uint8_t s_confidence_for_grade[] = {20, 50, 70, 85, 95};
  const bool off_wrist = (hdr->quality < 0);
  HRMData hrm_data = {
    .features = HRMFeature_BPM,
    .off_wrist = off_wrist,
    .hrm_bpm = hdr->bpm,
    .hrm_confidence = off_wrist
                          ? 0
                          : s_confidence_for_grade[PBL_MIN(
                                hdr->quality, (int8_t)PBL_ARRAY_SIZE(s_confidence_for_grade) - 1)],
  };
  hrm_manager_new_data_cb(&hrm_data);
#else
  PBL_LOG_WRN("Heart rate injection unsupported on this board (no HRM)");
#endif
}

#ifdef CONFIG_AUDIO_SIM_MIC
// -----------------------------------------------------------------------------------------
// Handle incoming microphone audio (QemuProtocol_MicAudio)
static void prv_mic_msg_callback(const uint8_t *data, uint32_t len) {
  // The host sends little-endian PCM, the byte order of every supported target
  pbl_audio_sim_mic_write(MIC, data, len / sizeof(int16_t));
}
#endif

// -----------------------------------------------------------------------------------------
// List of incoming message handlers
static const QemuMessageHandler s_qemu_endpoints[] = {
// IMPORTANT: These must be in sorted order!!
#ifdef CONFIG_SENSOR_ACCEL_SIM
  {QemuProtocol_Tap, prv_tap_msg_callback},
#endif
  {QemuProtocol_BluetoothConnection, prv_bluetooth_connection_msg_callback},
  {QemuProtocol_Compass, prv_compass_msg_callback},
#ifdef CONFIG_CHARGER_SIM
  {QemuProtocol_Battery, prv_battery_msg_callback},
#endif
#ifdef CONFIG_SENSOR_ACCEL_SIM
  {QemuProtocol_Accel, prv_accel_msg_callback},
#endif
  {QemuProtocol_TimeFormat, prv_time_format_msg_callback},
  {QemuProtocol_TimelinePeek, prv_timeline_peek_msg_callback},
  {QemuProtocol_ContentSize, prv_content_size_msg_callback},
  {QemuProtocol_HealthMetric, prv_health_metric_msg_callback},
  {QemuProtocol_HeartRate, prv_heart_rate_msg_callback},
#ifdef CONFIG_AUDIO_SIM_MIC
  {QemuProtocol_MicAudio, prv_mic_msg_callback},
#endif
  // Button messages are handled by QEMU directly
};

// -----------------------------------------------------------------------------------------
// Find handler from s_qemu_endpoints for a given protocol
static const QemuMessageHandler *prv_find_handler(uint16_t protocol_id) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_qemu_endpoints); ++i) {
    const QemuMessageHandler *handler = &s_qemu_endpoints[i];
    if (!handler || handler->protocol_id > protocol_id) {
      break;
    }

    if (handler->protocol_id == protocol_id) {
      return handler;
    }
  }

  return nullptr;
}

#ifdef CONFIG_VIBE_SIM
static bool s_vibe_on;

static void prv_vibe_observer(const struct pbl_vibe *vibe, int8_t strength, void *arg) {
  bool on = (strength != 0);

  if (on == s_vibe_on) {
    return;
  }

  s_vibe_on = on;

  QemuProtocolVibrationNotificationHeader notification = {
    .on = on ? 1 : 0,
  };
  qemu_serial_send(QemuProtocol_Vibration, (const uint8_t *)&notification, sizeof(notification));
}
#endif

// -----------------------------------------------------------------------------------------
void qemu_serial_init(void) {
  // Init our state variables
  qemu_serial_private_init_state(&s_qemu_state);

  const struct pbl_uart_config cfg = {.baudrate = UART_SERIAL_BAUD_RATE};

  (void)pbl_uart_configure(QEMU_UART, &cfg);
  (void)pbl_uart_rx_enable(QEMU_UART, prv_uart_rx, nullptr);

#if defined(CONFIG_CHARGER_SIM) && defined(CONFIG_QEMU)
  bool plugged = qemu_setting_get(QemuSetting_DefaultPluggedIn) != 0;

  pbl_charger_sim_set(
      pbl_charger_sim_get_percent(),
      battery_curve_lookup_voltage_by_percent(pbl_charger_sim_get_percent(), plugged), plugged);
#endif
#ifdef CONFIG_VIBE_SIM
  pbl_vibe_sim_set_observer(VIBE, prv_vibe_observer, nullptr);
#endif
}

// -----------------------------------------------------------------------------------------
// KernelMain callback triggered by our ISR handler when we detect a high water mark on our
//  receive buffer or a footer signature
static void prv_process_receive_buffer(void *context) {
  uint32_t msg_bytes;
  uint16_t protocol;

  // Clear the pending flag at entry so the next ISR-side trigger (footer
  // sighting, buffer-full, recv error) can queue another drain callback.
  // Without this, the flag stays true forever after the first callback,
  // any later "interesting" ISR event silently drops its callback request,
  // and once the ISR buffer fills the RX IRQ is disabled — no further drain
  // happens and the protocol stack wedges mid-transfer.
  s_qemu_state.callback_pending = false;

  // Process ISR receive buffer, see if we have a complete message
  // Prevent our ISR from putting more characters in while we muck with the receive buffer by
  //  disabling UART interrupts while we process it.
  while (true) {
    (void)pbl_uart_rx_disable(QEMU_UART);
    uint8_t *msg_ptr = qemu_serial_private_assemble_message(&s_qemu_state, &msg_bytes, &protocol);
    (void)pbl_uart_rx_enable(QEMU_UART, prv_uart_rx, nullptr);
    if (!msg_ptr) {
      break;
    }

    // Dispatch the received message
    PBL_LOG_DBG("Dispatching msg of len %" PRIu32 " for protocol %d", msg_bytes, protocol);
    const QemuMessageHandler *handler = prv_find_handler(protocol);
    if (!handler) {
      PBL_LOG_WRN("No handler for protocol: %d", protocol);
    } else {
      handler->callback(msg_ptr, msg_bytes);
    }
  }
}

// -----------------------------------------------------------------------------------------
static void prv_uart_rx(const struct pbl_uart *uart, uint8_t byte, void *arg) {
  // QEMU buffers the data stream until we're ready to consume more data by
  // reading from the UART again.

  // Add to circular buffer. It's safe to assume that the buffer has space
  // remaining as the RX interrupt will be disabled from the time the buffer
  // fills up until when the buffer is drained.
  bool success =
      pbl_shared_cbuf_write(&s_qemu_state.isr_buffer, &byte, 1, false /*advance_slackers*/);
  if (!success) {
    PBL_LOG_ERR("ISR buf too small 0x%x", byte);
    s_qemu_state.recv_error_count++;
  }

  bool buffer_full = false;
  if (!pbl_shared_cbuf_get_write_space_remaining(&s_qemu_state.isr_buffer)) {
    // There's no more room in the buffer, so disable the RX interrupt. No more
    // data will be read from the UART until prv_process_receive_buffer() is
    // run, draining the buffer and re-enabling the RX interrupt. QEMU will
    // buffer the remaining data until the interrupt is re-enabled.
    (void)pbl_uart_rx_disable(uart);
    buffer_full = true;
  }

  // Is it time to wake up the main thread?
  if (s_qemu_state.recv_error_count || buffer_full ||
      (byte == QEMU_FOOTER_LSB && s_qemu_state.prev_byte == QEMU_FOOTER_MSB)) {
    if (!s_qemu_state.callback_pending) {
      s_qemu_state.callback_pending = true;
      PebbleEvent e = {
        .type = PEBBLE_CALLBACK_EVENT,
        .callback = {.callback = prv_process_receive_buffer, .data = nullptr}
      };
      event_put_isr(&e);
    }
  }

  s_qemu_state.prev_byte = byte;
}

// -----------------------------------------------------------------------------------------
static void prv_send(const uint8_t *data, uint32_t len) {
  PBL_LOG_VERBOSE("Sending data:");
  PBL_LOG_HEXDUMP_VERBOSE(data, len);

  while (len--) {
    pbl_uart_poll_out(QEMU_UART, *data++);
  }
  pbl_uart_flush(QEMU_UART);
}

// -----------------------------------------------------------------------------------------
void qemu_serial_send(QemuProtocol protocol, const uint8_t *data, uint32_t len) {
  if (!s_qemu_state.initialized) {
    return;
  }

  pbl_mutex_lock(&s_qemu_state.qemu_comm_lock, PBL_FOREVER);

  // Send the header
  QemuCommChannelHdr hdr = (QemuCommChannelHdr){
    .signature = pbl_cpu_to_be16(QEMU_HEADER_SIGNATURE),
    .protocol = pbl_cpu_to_be16(protocol),
    .len = pbl_cpu_to_be16(len)
  };
  prv_send((uint8_t *)&hdr, sizeof(hdr));

  // Send the data
  prv_send(data, len);

  // Send the footer
  QemuCommChannelFooter footer =
      (QemuCommChannelFooter){.signature = pbl_cpu_to_be16(QEMU_FOOTER_SIGNATURE)};
  prv_send((uint8_t *)&footer, sizeof(footer));

  pbl_mutex_unlock(&s_qemu_state.qemu_comm_lock);
}

static void prv_log_ready(struct pbl_work *work) {
  PBL_LOG_INFO("Ready for communication.");
}

static PBL_DELAYED_WORK_DEFINE(s_ready_log_work, prv_log_ready);

void qemu_serial_notify_ready(void) {
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_ready_log_work, PBL_MSEC(READY_LOG_DELAY_MS));
}
