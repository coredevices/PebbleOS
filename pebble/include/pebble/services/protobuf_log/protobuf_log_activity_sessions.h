/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "protobuf_log.h"

#include <pebble/services/activity/activity.h>

/**
 * @defgroup services_protobuf_log_protobuf_log_activity_sessions Activity session log
 * @ingroup services_protobuf_log
 * @brief Activity sessions logged as protobuf events.
 * @{
 */

/**
 * @brief Convert a decoded activity session event.
 *
 * @param event_in Event holding an activity session.
 * @param[out] session_out Activity session.
 * @return true.
 */
bool protobuf_log_activity_sessions_decode(pebble_pipeline_Event *event_in,
                                           ActivitySession *session_out);

/** @} */
