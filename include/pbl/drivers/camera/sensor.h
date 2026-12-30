/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>

#include <pbl/drivers/camera.h>

/**
 * @defgroup drivers_camera_sensor Image sensor
 * @ingroup drivers_camera
 * @brief Image sensor class, for the cameras receiving their frames.
 *
 * An image sensor sends frames over a video bus to the interface that captures them, which is
 * the camera: it lists the modes of the sensor as its own, sets the one to capture in and has
 * the sensor send frames while it captures. A stopped sensor draws as little as it can, and may
 * forget its mode.
 *
 * Calls are made from task context and return 0 or a negative errno: @c -ENODEV if the sensor is
 * not ready.
 * @{
 */

struct pbl_camera_sensor;

/**
 * @brief Get the modes a sensor sends frames in.
 *
 * @param sensor Sensor.
 * @param[out] modes Its modes.
 * @param[out] num_modes How many.
 * @return 0 or a negative errno.
 */
int pbl_camera_sensor_get_modes(const struct pbl_camera_sensor *sensor,
                                const struct pbl_camera_mode **modes, size_t *num_modes);

/**
 * @brief Start sending frames.
 *
 * @param sensor Sensor.
 * @param mode One of its modes.
 * @return 0, @c -EINVAL for a mode the sensor lacks, or another negative errno.
 */
int pbl_camera_sensor_start(const struct pbl_camera_sensor *sensor,
                            const struct pbl_camera_mode *mode);

/**
 * @brief Stop sending frames.
 *
 * @param sensor Sensor.
 * @return 0 or a negative errno.
 */
int pbl_camera_sensor_stop(const struct pbl_camera_sensor *sensor);

/** @} */
