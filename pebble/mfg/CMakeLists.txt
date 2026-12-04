# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The active board's manufacturing sources.
if(CONFIG_SOC_QEMU_PEBBLE OR CONFIG_SOC_POSIX)
  set(mfg_board qemu)
elseif(CONFIG_BOARD_ASTERIX)
  set(mfg_board asterix)
elseif(CONFIG_BOARD_OBELIX)
  set(mfg_board obelix)
elseif(CONFIG_BOARD_GETAFIX)
  set(mfg_board getafix)
else()
  message(FATAL_ERROR "No MFG configuration for board ${PBL_BOARD}")
endif()

pbl_library()
pbl_library_sources_glob(*.c ${mfg_board}/*.c)
# Factory mode only goes into the recovery firmware.
pbl_library_sources_glob_ifdef(CONFIG_RECOVERY_FW mfg_mode/*.c)
