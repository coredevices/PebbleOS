# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0
#
# Board-level facts derived from the configuration.

if(NOT PBL_BOARD_RUNNERS AND NOT CONFIG_SOC_QEMU_PEBBLE AND NOT CONFIG_SOC_POSIX)
  message(FATAL_ERROR "Board ${PBL_BOARD} does not define any supported runners")
endif()
