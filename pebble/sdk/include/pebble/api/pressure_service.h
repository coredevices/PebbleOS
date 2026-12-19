/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup Foundation
//! @{

//! @addtogroup EventService
//! @{

//! @addtogroup PressureService
//! @{

//! Measure the air pressure.
//! @param[out] pressure_pa Air pressure in pascals (1 hPa = 100 Pa), not corrected to sea level
//! @return true on success, false if the watch has no pressure sensor or the measurement failed
bool pressure_service_peek(uint32_t *pressure_pa);

//! @} // group PressureService

//! @} // group EventService

//! @} // group Foundation
