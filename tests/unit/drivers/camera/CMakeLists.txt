# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_camera
  SOURCES
    drivers/base/device.c
    drivers/camera/camera.c
    drivers/camera/sensor/sensor.c
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_DRIVER_CAMERA_LOG_LEVEL=0
)
