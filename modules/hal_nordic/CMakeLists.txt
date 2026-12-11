# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_compile_definitions_ifdef(CONFIG_HAL_NORDIC_NRF52832 NRF52832_XXAA)
pbl_compile_definitions_ifdef(CONFIG_HAL_NORDIC_NRF52840 NRF52840_XXAA)
pbl_compile_definitions_ifdef(CONFIG_HAL_NORDIC_NRF54L15 NRF54L15_XXAA NRF_APPLICATION)
pbl_compile_definitions_ifdef(CONFIG_HAL_NORDIC_NRF54LM20A NRF54LM20A_ENGA_XXAA NRF_APPLICATION)
pbl_include_directories(
  .
  ${PBL_MODULES_DIR}/hal_nordic
  ${PBL_MODULES_DIR}/hal_nordic/hal
  ${PBL_MODULES_DIR}/hal_nordic/helpers
  ${PBL_MODULES_DIR}/hal_nordic/mdk
  ${PBL_MODULES_DIR}/hal_nordic/drivers/include
  ${PBL_MODULES_DIR}/hal_nordic/templates
)
