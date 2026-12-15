/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "accel_manager_types.h"

#include <stdbool.h>
#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/services/imu/units.h>

/**
 * @defgroup services_accel_manager Accelerometer manager
 * @ingroup services
 * @brief Shares the accelerometer between subscribers.
 *
 * Each subscriber is a client of the sensing subsystem, which samples the accelerometer for all of
 * them and decimates the samples to each subscriber's rate. They are copied into a buffer the
 * subscriber provides, and once it holds the requested number of samples, the subscriber's
 * callback runs on the task chosen at subscription. The manager also publishes shakes on
 * @ref accel_shake_chan and double taps to @ref accel_double_tap_chan, each with its
 * axis and direction packed in the data (accel_tap_unpack()), and detects them while a task
 * subscribes to them.
 *
 * The @c sys_ functions are syscalls usable from unprivileged code; subscription handles passed in
 * from userspace are validated with accel_manager_is_task_subscription().
 * @{
 */

/**
 * @brief Called when a subscriber's sample buffer is full.
 *
 * No further callback is posted until accel_manager_consume_samples() is called, so each call
 * must end with one, even of 0 samples, unless the subscription has been dropped meanwhile. It
 * handles the next batch itself while the consume reports more. The buffer can hold fewer samples
 * than requested if it was changed meanwhile.
 *
 * @param context Context given to accel_manager_data_subscribe().
 */
typedef void (*AccelDataReadyCallback)(void *context);

/** @brief Shakes. Data: accel_tap_pack(). */
PBL_WIRE_CHANNEL_DECLARE(accel_shake_chan);

/** @brief Double taps. Data: accel_tap_pack(). */
PBL_WIRE_CHANNEL_DECLARE(accel_double_tap_chan);

/**
 * @brief Shakes, while the motion backlight is enabled. Data: accel_tap_pack().
 *
 * Subscribing to them does not enable shake detection: accel_manager_set_motion_backlight_enabled()
 * does.
 */
PBL_WIRE_CHANNEL_DECLARE(accel_motion_backlight_chan);

/**
 * @brief Pack a shake or double tap into subscriber data.
 *
 * @param axis Axis.
 * @param direction Direction along the axis, -1 or 1.
 * @return Subscriber data.
 */
static inline void *accel_tap_pack(IMUCoordinateAxis axis, int32_t direction) {
  return (void *)(((uintptr_t)axis & 0xFFU) | ((uintptr_t)(uint8_t)(int8_t)direction << 8));
}

/**
 * @brief Unpack a shake or double tap from subscriber data.
 *
 * @param data Subscriber data.
 * @param[out] axis Axis.
 * @param[out] direction Direction along the axis, -1 or 1.
 */
static inline void accel_tap_unpack(void *data, IMUCoordinateAxis *axis, int32_t *direction) {
  const uintptr_t v = (uintptr_t)data;
  *axis = (IMUCoordinateAxis)(v & 0xFFU);
  *direction = (int8_t)(uint8_t)(v >> 8);
}

/** @brief Opaque accelerometer subscription. */
typedef struct AccelManagerState AccelManagerState;

/**
 * @brief Get the maximum number of samples that can be batched per update.
 *
 * @return Depth of the accelerometer's hardware FIFO, in samples.
 */
uint32_t accel_manager_get_max_samples_per_update(void);

/** @brief Syscall for accel_manager_get_max_samples_per_update(). */
uint32_t sys_accel_manager_get_max_samples_per_update(void);

/**
 * @brief Initialize the accelerometer manager.
 *
 * Applies the saved motion sensitivity.
 */
void accel_manager_init(void);

/**
 * @brief Enable or disable the accelerometer.
 *
 * While disabled, sampling and shake/double tap detection are stopped; enabling restores the
 * configuration required by the current subscribers.
 *
 * @param on true to enable, false to disable.
 */
void accel_manager_enable(bool on);

/**
 * @brief Enable or disable shake detection for the motion backlight.
 *
 * While enabled, shakes are also published on @ref accel_motion_backlight_chan. When disabled,
 * shake detection is only active while a task subscribes to @ref accel_shake_chan.
 *
 * @param enabled true to subscribe, false to unsubscribe.
 */
void accel_manager_set_motion_backlight_enabled(bool enabled);

/**
 * @brief Set whether the device is worn the other way up, inverting X and Y.
 *
 * @param rotated true if rotated by 180 degrees.
 */
void accel_manager_set_rotated(bool rotated);

/**
 * @brief Read the current accelerometer sample.
 *
 * @param[out] accel_data Latest sample.
 * @return 0 on success, nonzero if the driver failed to read a sample.
 */
int accel_manager_peek(AccelData *accel_data);

/** @brief Syscall for accel_manager_peek(). */
int sys_accel_manager_peek(AccelData *accel_data);

/**
 * @brief Check whether a sampling rate is one of the AccelSamplingRate values.
 *
 * @param rate Sampling rate.
 * @return true if supported.
 */
bool accel_manager_is_supported_rate(AccelSamplingRate rate);

/**
 * @brief Subscribe to accelerometer data.
 *
 * @p data_cb is called with @p context on @p handler_task whenever the buffer set with
 * accel_manager_set_sample_buffer() holds the requested number of samples.
 *
 * @param rate Sampling rate.
 * @param data_cb Callback invoked when data is available.
 * @param context Context passed to @p data_cb.
 * @param handler_task Task on which @p data_cb runs: App, Worker, Main, SysWorkq or
 *                     SysWorkqHigh.
 * @return Subscription allocated on the kernel heap; free it with
 *         accel_manager_data_unsubscribe().
 */
AccelManagerState *accel_manager_data_subscribe(AccelSamplingRate rate,
                                                AccelDataReadyCallback data_cb, void *context,
                                                PebbleTask handler_task);

/**
 * @brief Syscall for accel_manager_data_subscribe().
 *
 * Unprivileged callers always get the callback on their own task (App or Worker), and an
 * unsupported @p rate is replaced with @ref ACCEL_SAMPLING_25HZ.
 */
AccelManagerState *sys_accel_manager_data_subscribe(AccelSamplingRate rate,
                                                    AccelDataReadyCallback data_cb, void *context,
                                                    PebbleTask handler_task);

/**
 * @brief Check that a subscription exists and delivers its data to a task.
 *
 * @param state Subscription.
 * @param task Task.
 * @return true if @p state is a current subscription of @p task.
 */
bool accel_manager_is_task_subscription(const AccelManagerState *state, PebbleTask task);

/**
 * @brief Remove a subscription and free it.
 *
 * @param state Subscription to remove.
 * @return true if a data callback was posted and hasn't been consumed yet, including one running.
 */
bool accel_manager_data_unsubscribe(AccelManagerState *state);

/** @brief Syscall for accel_manager_data_unsubscribe(). */
bool sys_accel_manager_data_unsubscribe(AccelManagerState *state);

/**
 * @brief Remove every subscription that delivers its data to @p task.
 *
 * @param task Task whose subscriptions to remove.
 */
void accel_manager_remove_task_subscriptions(PebbleTask task);

/**
 * @brief Change the sampling rate of a subscription.
 *
 * Jitter-inducing subsampling may be used to reach the requested rate.
 *
 * @param state Subscription to reconfigure.
 * @param rate New sampling rate.
 * @retval 0 Success.
 * @retval -EINVAL @p rate is not one of the AccelSamplingRate values.
 */
int accel_manager_set_sampling_rate(AccelManagerState *state, AccelSamplingRate rate);

/** @brief Syscall for accel_manager_set_sampling_rate(), returning -1 on error. */
int sys_accel_manager_set_sampling_rate(AccelManagerState *state, AccelSamplingRate rate);

/**
 * @brief Use the lowest jitter-free sampling rate of at least @p min_rate_mHz.
 *
 * Only 12.5 Hz is currently supported; requesting more asserts.
 *
 * @param state Subscription to reconfigure.
 * @param min_rate_mHz Lowest acceptable sampling rate, in millihertz.
 * @return Resulting sampling rate in millihertz, 0 if no rate is high enough.
 */
uint32_t accel_manager_set_jitterfree_sampling_rate(AccelManagerState *state,
                                                    uint32_t min_rate_mHz);

/**
 * @brief Set the buffer that receives a subscription's samples.
 *
 * Empties the buffer and bumps its generation. An event already out stays out until its consume,
 * which then sees the new generation.
 *
 * @param state Subscription.
 * @param buffer Buffer of at least @p samples_per_update samples, owned by the caller. Can be NULL
 *               when @p samples_per_update is 0.
 * @param samples_per_update Samples to batch before calling the data callback, 0 to drop all
 *                           data. Must not exceed accel_manager_get_max_samples_per_update().
 * @retval 0 Success.
 * @retval -EINVAL @p samples_per_update is too large.
 */
int accel_manager_set_sample_buffer(AccelManagerState *state, AccelRawData *buffer,
                                    uint32_t samples_per_update);

/** @brief Syscall for accel_manager_set_sample_buffer(), returning -1 on error. */
int sys_accel_manager_set_sample_buffer(AccelManagerState *state, AccelRawData *buffer,
                                        uint32_t samples_per_update);

/**
 * @brief Get the number of samples currently in a subscription's buffer.
 *
 * @param state Subscription.
 * @param[out] timestamp_ms Timestamp of the first buffered sample, in milliseconds.
 * @param[out] generation Buffer generation, to pass to accel_manager_consume_samples().
 * @return Number of buffered samples.
 */
uint32_t accel_manager_get_num_samples(AccelManagerState *state, uint64_t *timestamp_ms,
                                       uint32_t *generation);

/** @brief Syscall for accel_manager_get_num_samples(). */
uint32_t sys_accel_manager_get_num_samples(AccelManagerState *state, uint64_t *timestamp_ms,
                                           uint32_t *generation);

/**
 * @brief Finish handling a data callback, so the next one can be posted.
 *
 * With the current generation and @p samples above 0, the buffer is emptied and samples not
 * consumed are dropped. With @p samples 0 or an older generation, the buffer is kept.
 *
 * @param state Subscription.
 * @param samples Number of samples processed by the subscriber.
 * @param generation Generation from accel_manager_get_num_samples().
 * @param[out] more true if the refilled buffer already holds the next batch. The running callback
 *                  handles it, since no new one is posted for it.
 * @return false if @p samples is from the current generation and didn't match the number of
 *         buffered samples.
 */
bool accel_manager_consume_samples(AccelManagerState *state, uint32_t samples, uint32_t generation,
                                   bool *more);

/** @brief Syscall for accel_manager_consume_samples(). */
bool sys_accel_manager_consume_samples(AccelManagerState *state, uint32_t samples,
                                       uint32_t generation, bool *more);

/**
 * @brief Make shake detection sensitive enough to trigger on small movements.
 *
 * Used to leave low power mode as soon as a stationary watch is moved.
 *
 * @param high_sensitivity true for high sensitivity, false for the normal setting.
 */
void accel_enable_high_sensitivity(bool high_sensitivity);

/**
 * @brief Set the motion sensitivity from the user preference.
 *
 * Only has an effect on accelerometers that support adjustable sensitivity.
 *
 * @param sensitivity_percent Sensitivity from 0 (least) to 100 (most sensitive).
 */
void accel_manager_update_sensitivity(uint8_t sensitivity_percent);

/**
 * @brief Check whether the watch has been idle.
 *
 * Compares the last read sample with the position captured on the hourly analytics heartbeat,
 * without reading the hardware.
 *
 * @return true if no significant movement was seen since then.
 */
bool accel_is_idle(void);

/** @} */
