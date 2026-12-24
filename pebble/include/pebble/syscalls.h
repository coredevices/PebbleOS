/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/kernel/compiler.h>
#include <pbl/pp/session.h>
#include <pbl/util/time.h>

#include <logging/logging_private.h>
#include <pebble/applib/app_comm.h>
#include <pebble/applib/app_exit_reason.h>
#include <pebble/applib/app_inbox.h>
#include <pebble/applib/app_launch_reason.h>
#include <pebble/applib/app_logging.h>
#include <pebble/applib/app_outbox.h>
#include <pebble/applib/app_timer.h>
#include <pebble/applib/app_watch_info.h>
#include <pebble/applib/app_worker.h>
#include <pebble/applib/data_logging.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/quiet_time.h>
#include <pebble/applib/tick_timer_service.h>
#include <pebble/applib/unobstructed_area_service_private.h>
#include <pebble/graphics/fonts/fonts.h>
#include <pebble/graphics/ui/window_stack_animation.h>
#include <pebble/process_management/pebble_process_info.h>
#include <pebble/process_management/pebble_process_md.h>
#include <pebble/services/accel_manager.h>
#include <pebble/services/activity/activity.h>
#include <pebble/services/activity/health_events.h>
#include <pebble/services/app_glances/app_glance_service.h>
#include <pebble/services/app_inbox_service.h>
#include <pebble/services/battery/battery_state.h>
#include <pebble/services/ble_central.h>
#include <pebble/services/clock.h>
#include <pebble/services/ecompass.h>
#include <pebble/services/evented_timer.h>
#include <pebble/services/hrm/hrm_manager.h>
#include <pebble/services/plugin_service.h>
#include <pebble/services/speaker/note_sequence.h>
#include <pebble/services/speaker/track.h>
#include <pebble/services/time.h>
#include <pebble/services/timeline/timeline_resources.h>
#include <pebble/services/vibe_pattern.h>
#include <pebble/services/voice/voice.h>
#include <pebble/services/wakeup.h>
#include <pebble/shell/prefs.h>

time_t sys_get_time(void);
void sys_get_time_ms(time_t *t, uint16_t *out_ms);
uint64_t sys_get_ticks(void);
struct pbl_tm *sys_gmtime_r(const time_t *timep, struct pbl_tm *result);
struct pbl_tm *sys_localtime_r(const time_t *timep, struct pbl_tm *result);
void sys_copy_timezone_abbr(char *timezone_abbr, time_t time);
time_t sys_time_start_of_today(void);

void sys_evented_timer_consume(uint32_t timer_id, EventedTimerCallback *out_cb, void **out_cb_data);

void sys_compositor_app_render_ready(void);
void sys_process_exit(void);
void sys_current_process_schedule_callback(pbl_work_call_fn_t async_cb, void *ctx);
void sys_process_get_call(struct pbl_task_call *call);

void sys_pbl_log(LogBinaryMessage *log_message, uint32_t flags);

[[noreturn]] void sys_app_fault(uint32_t stashed_lr);

bool sys_resource_is_valid(ResAppNum app_num, uint32_t resource_id);
size_t sys_resource_size(ResAppNum app_num, uint32_t handle);
size_t sys_resource_load_range(ResAppNum app_num, uint32_t h, uint32_t start_bytes, uint8_t *buffer,
                               size_t num_bytes);

const uint8_t *sys_resource_read_only_bytes(ResAppNum app_num, uint32_t resource_id,
                                            size_t *num_bytes_out);

uint32_t sys_resource_get_and_cache(ResAppNum app_num, uint32_t resource_id);

[[noreturn]] void sys_exit(void);

GFont sys_font_get_system_font(const char *font_key);
void sys_font_reload_font(FontInfo *fontinfo);
// Copies the font with which the pack in slot extends base_resource_id.
// Returns false if the slot is the primary one, empty, or doesn't extend that font.
bool sys_font_get_language_font(uint32_t base_resource_id, uint8_t slot, FontInfo *font_out);

bool sys_vibe_pattern_enqueue_step_raw(uint32_t step_duration_ms, int32_t strength);
bool sys_vibe_pattern_enqueue_step(uint32_t step_duration_ms, bool on);
bool sys_vibe_pattern_enqueue_effect(VibeEffect effect, uint8_t scale);
void sys_vibe_pattern_hold(uint32_t duration_ms, uint8_t scale);
void sys_vibe_pattern_trigger_start(void);
void sys_vibe_pattern_clear(void);
void sys_vibe_history_start_collecting(void);
void sys_vibe_history_stop_collecting(void);
bool sys_vibe_history_was_vibrating(uint64_t time_search);
int32_t sys_vibe_get_vibe_strength(void);

bool sys_speaker_play_note_seq(const SpeakerNote *notes, uint32_t num_notes, uint8_t priority,
                               uint8_t volume);
bool sys_speaker_play_tone(uint16_t freq_hz, uint16_t duration_ms, uint8_t waveform,
                           uint8_t velocity, uint8_t priority, uint8_t volume);
bool sys_speaker_play_tracks(const SpeakerTrack *tracks, uint32_t num_tracks, uint8_t priority,
                             uint8_t volume);
bool sys_speaker_stream_open(uint8_t priority, uint8_t volume, uint8_t format);
uint32_t sys_speaker_stream_write(const void *data, uint32_t num_bytes);
void sys_speaker_stream_close(void);
void sys_speaker_stop(void);
void sys_speaker_set_volume(uint8_t volume);
uint8_t sys_speaker_get_state(void);
void sys_speaker_register_finish(void);
bool sys_speaker_is_muted(void);

//! Captures local microphone PCM for the app. See mic_capture.h.
int32_t sys_mic_capture_start(void);
uint32_t sys_mic_capture_read(uint32_t session, int16_t *samples);
void sys_mic_capture_stop(uint32_t session);
bool sys_mic_capture_is_active(uint32_t session);

//! Streams the app's microphone to the phone. See mic_stream.h.
uint8_t sys_mic_stream_start(uint32_t *stream_id);
void sys_mic_stream_stop(void);

//! Connects the app to Bluetooth LE accessories. See ble_central.h. The BLECentralResult values
//! are returned as uint32_t.
bool sys_ble_central_is_supported(void);
uint32_t sys_ble_central_open(void);
void sys_ble_central_close(void);
uint32_t sys_ble_central_scan_start(const BLECentralScanRequest *req);
uint32_t sys_ble_central_scan_stop(void);
uint32_t sys_ble_central_connect(const BLEAddress *addr, uint32_t timeout_ms, uint32_t priority,
                                 BLEConnection *conn);
uint32_t sys_ble_central_disconnect(BLEConnection conn);
uint32_t sys_ble_central_set_priority(BLEConnection conn, uint32_t priority);
uint32_t sys_ble_central_discover(BLEConnection conn, const Uuid *service, const Uuid *chrs,
                                  uint32_t num_chrs);
uint32_t sys_ble_central_read(BLEConnection conn, uint32_t handle);
uint32_t sys_ble_central_write(BLEConnection conn, uint32_t handle, const void *data, uint32_t len,
                               bool with_rsp);
uint32_t sys_ble_central_subscribe(BLEConnection conn, uint32_t cccd_handle, uint32_t value);
uint32_t sys_ble_central_get_mtu(BLEConnection conn);
uint32_t sys_ble_central_pop_event(void *buf, uint32_t size, uint32_t *dropped);

//! The part of the Listening banner's bar left to the app. See layer_get_mic_accessory_bounds.
bool sys_mic_banner_get_accessory_area(GRect *area_out);

void sys_get_app_uuid(Uuid *uuid);
bool sys_app_is_watchface(void);
AppInstallId sys_app_manager_get_current_app_id(void);
AppInstallId sys_worker_manager_get_current_worker_id(void);

//! Return the resource number of the current context. If the kernel is asking, SYSTEM_APP is
//! returned. If the app is asking, the current bank is returned.
ResAppNum sys_get_current_resource_num(void);

Version sys_get_current_app_sdk_version(void);
PlatformType sys_get_current_app_sdk_platform(void);

bool sys_get_current_app_is_js_allowed(void);
void sys_app_log(size_t length, void *log_buffer);

DataLoggingSessionRef sys_data_logging_create(uint32_t tag, DataLoggingItemType type,
                                              uint16_t item_size, void *buffer, bool resume);
void sys_data_logging_finish(DataLoggingSessionRef logging_session);
DataLoggingResult sys_data_logging_log(DataLoggingSessionRef logging_session, const void *data,
                                       uint32_t num_items);

size_t sys_strftime(char *s, size_t maxsize, const char *format, const struct pbl_tm *tim_p,
                    char *locale);

BatteryChargeState sys_battery_get_charge_state(void);
uint16_t sys_notification_service_get_count(void);

int sys_pressure_read(uint32_t *pa);

bool sys_activity_get_metric(ActivityMetric metric, uint32_t history_len, int32_t *history);
bool sys_activity_get_minute_history(HealthMinuteData *minute_data, uint32_t *num_records,
                                     time_t *utc_start);
bool sys_activity_get_step_averages(enum pbl_weekday day_of_week, ActivityMetricAverages *averages);
bool sys_activity_get_sessions(uint32_t *session_entries, ActivitySession *sessions);
bool sys_activity_sessions_is_session_type_ongoing(ActivitySessionType type);
bool sys_activity_prefs_heart_rate_is_enabled(void);

// Expose whether Activity is initialized to user/applib code.
bool sys_activity_is_initialized(void);

//! Whether the current process may read health data.
bool sys_activity_health_allowed(void);

bool sys_light_is_on(void);
void sys_light_enable_interaction(void);
void sys_light_enable(bool enable);
void sys_light_enable_respect_settings(bool enable);
void sys_light_reset_to_timed_mode(void);
void sys_light_set_color_rgb888(uint32_t rgb);
void sys_light_set_system_color(void);

bool sys_mobile_app_is_connected_debounced(void);
bool sys_pebblekit_is_connected_debounced(void);

bool sys_touch_service_is_enabled(void);
void sys_touch_reset(void);

//! Read the system and app-twin touch-navigation gates. The dispatcher runs on the app task,
//! which is unprivileged for third-party apps, so these reads cannot touch the service's mutex
//! and statics directly. Not exported to the SDK.
bool sys_touch_nav_enabled(void);
bool sys_touch_app_nav_active(void);

//! Mark whether the calling task has a live raw-slot touch subscription
//! (touch_service_subscribe). Drives touch_has_app_subscribers(); the shared
//! per-task touch subscription cannot distinguish the raw slot from
//! the nav twins' system slot. Not exported to the SDK.
void sys_touch_set_raw_subscribed(bool subscribed);

//! Tell the tick timer which units the calling task's tick timer service needs, so the tick event
//! only comes every second while some task wants seconds, and send the task its first tick. Not
//! exported to the SDK.
void sys_tick_timer_subscribe(TimeUnits units);

//! Undo sys_tick_timer_subscribe() for the calling task. Not exported to the SDK.
void sys_tick_timer_unsubscribe(void);

//! Publish the foreground ActionBarLayer snapshot to the current task's touch-nav state so a tap on
//! the bar is routed into its UP/SELECT/DOWN zone. \a frame is the bar rectangle in global
//! coordinates and \a icon_mask its per-zone icon bits (bit0 = UP, bit1 = SELECT, bit2 = DOWN); a
//! NULL \a frame clears the snapshot. Not exported to the SDK.
void sys_touch_set_action_bar(const GRect *frame, uint8_t icon_mask);

//! Mark whether the app task's touch-nav dispatcher is installed. Only acts on the app task. Not
//! exported to the SDK.
void sys_touch_set_app_nav_active(bool active);

bool sys_app_inbox_service_register(uint8_t *storage, size_t storage_size,
                                    AppInboxMessageHandler message_handler,
                                    AppInboxDroppedHandler dropped_handler);
uint32_t sys_app_inbox_service_unregister(uint8_t *storage);
bool sys_app_inbox_service_get_consumer_info(AppInboxServiceTag tag,
                                             AppInboxConsumerInfo *info_out);
void sys_app_inbox_service_consume(AppInboxConsumerInfo *consumer_info);

void sys_app_outbox_send(const uint8_t *data, size_t length, AppOutboxSentHandler sent_handler,
                         void *cb_ctx);

bool sys_app_pp_send_data(struct pbl_pp_session *session, uint16_t endpoint_id, const uint8_t *data,
                          uint16_t length);

struct pbl_pp_session *sys_app_pp_get_comm_session(void);

bool sys_app_pp_has_capability(enum pbl_pp_capability capability);

bool sys_system_pp_has_capability(enum pbl_pp_capability capability);

bool sys_app_glance_update(const Uuid *uuid, const AppGlance *glance);

bool sys_app_worker_is_running(void);
AppWorkerResult sys_app_worker_launch(void);
AppWorkerResult sys_app_worker_kill(void);
void sys_launch_app_for_worker(void);

WakeupId sys_wakeup_schedule(time_t timestamp, int32_t reason, bool notify_if_missed);
void sys_wakeup_delete(WakeupId wakeup_id);
void sys_wakeup_cancel_all_for_app(void);
time_t sys_wakeup_query(WakeupId wakeup_id);

AppLaunchReason sys_process_get_launch_reason(void);
ButtonId sys_process_get_launch_button(void);
uint32_t sys_process_get_launch_args(void);
AppQuickLaunchAction sys_process_get_quick_launch_action(void);
AppExitReason sys_process_get_exit_reason(void);
void sys_process_set_exit_reason(AppExitReason exit_reason);
void sys_process_get_wakeup_info(WakeupInfo *info);

//! Get the meta-data for the current process
const PebbleProcessMd *sys_process_manager_get_current_process_md(void);

//! Get the SDK type for the current process
ProcessAppSDKType sys_process_manager_get_current_process_sdk_type(void);

//! Copy UUID for the current process.
//! @return True if the UUID was successfully copied.
bool sys_process_manager_get_current_process_uuid(Uuid *uuid_out);

//! Get the AppInstallId for the current process
AppInstallId sys_process_manager_get_current_process_id(void);

uint32_t sys_stack_free_bytes(void);

void sys_i18n_get_locale(char *buf);
void sys_i18n_get_with_buffer(const char *string, char *buffer, size_t length);
size_t sys_i18n_get_length(const char *string);

//! @return true if dark mode is on. Unlike system_theme_is_dark_mode(), this also answers for
//! third-party apps.
bool sys_dark_mode_is_active(void);

//! Get the time of the next enabled alarm.
//! @param timestamp_out Set to the UTC time of the next enabled alarm.
//! @return True if at least one enabled alarm is scheduled.
bool sys_alarm_get_next_enabled(time_t *timestamp_out);

UnitsDistance sys_shell_prefs_get_units_distance(void);

bool sys_touch_haptics_is_enabled(void);

#ifdef CONFIG_ORIENTATION_MANAGER
bool sys_display_orientation_is_left(void);
#endif

void sys_profiler_init(void);
void sys_profiler_start(void);
void sys_profiler_stop(void);
void sys_profiler_print_stats(void);

//! @internal
//! Takes the result of a message from the kernel.
//! @return false if @p token is not a pending result
bool sys_app_outbox_take_sent(void *token, AppOutboxSentHandler *sent_handler, void **cb_ctx,
                              AppOutboxStatus *status);

//! @internal Get the watch color from mfg info
WatchInfoColor sys_watch_info_get_color(void);

//! @internal
//! Reads a recent unobstructed area event.
//! @param seq Sequence number of the event, from the notification
//! @param event Where to write the event
//! @return false if the event is too old to be kept
bool sys_unobstructed_area_get_event(uint32_t seq, UnobstructedAreaEvent *event);

/**
 * @brief Syscall wrapper of pbl_tz_utc_to_local(), for unprivileged code.
 *
 * @param t UTC time.
 * @return Local time.
 */
time_t sys_time_utc_to_local(time_t t);

/** @brief Syscall for accel_manager_get_max_samples_per_update(). */
uint32_t sys_accel_manager_get_max_samples_per_update(void);

/** @brief Syscall for accel_manager_peek(). */
int sys_accel_manager_peek(AccelData *accel_data);

/**
 * @brief Syscall for accel_manager_data_subscribe().
 *
 * Unprivileged callers always get the callback on their own task (App or Worker), and an
 * unsupported @p rate is replaced with @ref ACCEL_SAMPLING_25HZ.
 */
AccelManagerState *sys_accel_manager_data_subscribe(AccelSamplingRate rate,
                                                    AccelDataReadyCallback data_cb, void *context,
                                                    PebbleTask handler_task);

/** @brief Syscall for accel_manager_data_unsubscribe(). */
bool sys_accel_manager_data_unsubscribe(AccelManagerState *state);

/** @brief Syscall for accel_manager_set_sampling_rate(), returning -1 on error. */
int sys_accel_manager_set_sampling_rate(AccelManagerState *state, AccelSamplingRate rate);

/** @brief Syscall for accel_manager_set_sample_buffer(), returning -1 on error. */
int sys_accel_manager_set_sample_buffer(AccelManagerState *state, AccelRawData *buffer,
                                        uint32_t samples_per_update);

/** @brief Syscall for accel_manager_get_num_samples(). */
uint32_t sys_accel_manager_get_num_samples(AccelManagerState *state, uint64_t *timestamp_ms,
                                           uint32_t *generation);

/** @brief Syscall for accel_manager_consume_samples(). */
bool sys_accel_manager_consume_samples(AccelManagerState *state, uint32_t samples,
                                       uint32_t generation, bool *more);

/**
 * @brief Get the last wakeup that fired for the running app.
 *
 * @param[out] info Wakeup, zeroed unless the caller is the app it fired for.
 */
void sys_wakeup_get_fired(WakeupInfo *info);

/**
 * @brief Get the index of a plugin service, registering it if needed.
 *
 * @param uuid UUID of the service, or NULL for the one of the current process; unprivileged
 *             callers can only use their own.
 * @return Non-negative index, or -1 on error.
 */
int16_t sys_plugin_service_get_index(const Uuid *uuid);

/**
 * @brief Subscribe the calling process to the events of a plugin service, or unsubscribe it.
 *
 * @param index Index of the service; unprivileged callers can only use their own.
 * @param subscribe true to subscribe, false to unsubscribe.
 */
void sys_plugin_service_subscribe(uint16_t index, bool subscribe);

/**
 * @brief Send an event to the subscribed app and worker of a plugin service.
 *
 * @param index Index of the service; unprivileged callers can only use their own.
 * @param type Event type.
 * @param data Event data.
 */
void sys_plugin_service_send(uint16_t index, uint8_t type, const PluginEventData *data);

/**
 * @brief Take an event posted to the calling process.
 *
 * @param token Token the event was posted with.
 * @param[out] index Index of the service.
 * @param[out] type Event type.
 * @param[out] data Event data.
 * @return false if @p token is not an event pending for the calling process.
 */
bool sys_plugin_service_take(void *token, uint16_t *index, uint8_t *type, PluginEventData *data);

/**
 * @brief Check whether the current task is subscribed to the compass.
 *
 * @return true if subscribed.
 */
bool sys_ecompass_service_subscribed(void);

/** @brief Syscall for ecompass_get_last_heading(). */
void sys_ecompass_get_last_heading(CompassHeadingData *data);

/**
 * @brief Read a health event.
 *
 * @param id Identifier the subscriber was notified with.
 * @param[out] event Event, left untouched on failure.
 * @retval 0 The event was read.
 * @retval -ENOENT The event was overwritten by newer ones.
 * @retval -EPERM The calling task has no health permission.
 */
int sys_health_events_get(void *id, struct health_event *event);

/**
 * @brief Syscall wrapper of voice_start_dictation().
 *
 * @param session_type Type of session; out of range values are rejected.
 * @return Session id, or @ref VOICE_SESSION_ID_INVALID.
 */
VoiceSessionId sys_voice_start_dictation(VoiceEndpointSessionType session_type);

/**
 * @brief Syscall wrapper of voice_stop_dictation().
 *
 * @param session_id Session returned by voice_start_dictation().
 */
void sys_voice_stop_dictation(VoiceSessionId session_id);

/**
 * @brief Syscall wrapper of voice_cancel_dictation().
 *
 * @param session_id Session returned by voice_start_dictation().
 */
void sys_voice_cancel_dictation(VoiceSessionId session_id);

/**
 * @brief Read the transcription of the last session, if the calling task started it.
 *
 * @param buffer Buffer for the text, truncated to fit and terminated, or nullptr.
 * @param buffer_size Size of @p buffer, or 0.
 * @return Length of the text copied, or the full length when @p buffer is nullptr; 0 when
 *         there is none for the calling task.
 */
size_t sys_voice_get_transcription(char *buffer, size_t buffer_size);

/**
 * @brief Read the timestamp of the last session's result, for NLP sessions.
 *
 * @return The timestamp, or 0 when there is none for the calling task.
 */
uint32_t sys_voice_get_timestamp(void);

/**
 * @brief Read an event of a subscription of the calling task.
 *
 * @param id Identifier the subscriber was notified with.
 * @param[out] event Event.
 * @return false if the event is for another task, was overwritten by newer ones, or the caller
 * has no health permission.
 */
bool sys_hrm_manager_get_event(void *id, PebbleHRMEvent *event);

/**
 * @brief Subscribe an app or worker to sensor updates.
 *
 * SysWorkq clients subscribe with hrm_manager_subscribe_with_callback() instead. An existing
 * subscription of the calling app or worker is replaced, keeping its session reference. Events are
 * notified to @ref hrm_chan for the caller's task. Foreground apps with an interval of at most
 * @ref HRM_LOW_LATENCY_MAX_INTERVAL_S get low latency updates.
 *
 * @param app_id Caller's app install id.
 * @param update_interval_s Requested update interval, in seconds.
 * @param expire_s Seconds after which the subscription expires, 0 for never.
 * @param features Requested features.
 * @return Session reference.
 */
HRMSessionRef sys_hrm_manager_app_subscribe(AppInstallId app_id, uint32_t update_interval_s,
                                            uint16_t expire_s, HRMFeature features);

/**
 * @brief Get the subscription of an app or worker.
 *
 * Not for SysWorkq subscriptions.
 *
 * @param app_id App install id.
 * @return Session reference, @ref HRM_INVALID_SESSION_REF if none.
 */
HRMSessionRef sys_hrm_manager_get_app_subscription(AppInstallId app_id);

/**
 * @brief Unsubscribe, turning the sensor off if no longer needed.
 *
 * @param session Session reference.
 * @return true on success, false if the subscription was not found.
 */
bool sys_hrm_manager_unsubscribe(HRMSessionRef session);

/**
 * @brief Change the features of a subscription.
 *
 * A subscription without features is kept but ignored: it never turns the sensor on and
 * receives no data.
 *
 * @param session Session reference.
 * @param features Requested features.
 * @return true on success, false if the subscription was not found.
 */
bool sys_hrm_manager_set_features(HRMSessionRef session, HRMFeature features);

/**
 * @brief Change the update interval and expiration of a subscription.
 *
 * @param session Session reference.
 * @param update_interval_s Requested update interval, in seconds.
 * @param expire_s Seconds from now after which the subscription expires, 0 for never.
 * @return true on success, false if the subscription was not found.
 */
bool sys_hrm_manager_set_update_interval(HRMSessionRef session, uint32_t update_interval_s,
                                         uint16_t expire_s);

/**
 * @brief Get information on a subscription.
 *
 * @param session Session reference.
 * @param[out] app_id If not NULL, app install id of the subscriber.
 * @param[out] update_interval_s If not NULL, update interval, in seconds.
 * @param[out] expire_s If not NULL, seconds until expiration, 0 for never.
 * @param[out] features If not NULL, requested features.
 * @return true on success, false if the subscription was not found.
 */
bool sys_hrm_manager_get_subscription_info(HRMSessionRef session, AppInstallId *app_id,
                                           uint32_t *update_interval_s, uint16_t *expire_s,
                                           HRMFeature *features);

/**
 * @brief Check whether a heart rate monitor is present and accessible.
 *
 * @return true if the HRM service is built in (@c CONFIG_SERVICE_HRM).
 */
bool sys_hrm_manager_is_hrm_present(void);

/**
 * @brief Syscall version of timeline_resources_get_id().
 *
 * Validates the buffers of unprivileged callers.
 *
 * @param timeline_res Timeline resource and the app that published it.
 * @param size Icon size.
 * @param[out] res_info_out Resolved resource; zeroed on invalid arguments.
 */
void sys_timeline_resources_get_id(const TimelineResourceInfo *timeline_res,
                                   TimelineResourceSize size, AppResourceInfo *res_info_out);
