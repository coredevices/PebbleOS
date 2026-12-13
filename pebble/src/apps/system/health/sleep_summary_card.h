/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include "data.h"

#include <pebble/graphics/ui/ui.h>

////////////////////////////////////////////////////////////////////////////////////////////////////
// API Functions
//

//! Creates a layer with extra data
//! @param health_data A pointer to the health data buffer
//! @return A pointer to the newly allocated layer
Layer *health_sleep_summary_card_create(HealthData *health_data);

//! Health activity summary select click handler
//! @param layer A pointer to an existing layer with extra data
void health_sleep_summary_card_select_click_handler(Layer *layer);

//! Destroy a layer with extra data
//! @param base_layer A pointer to an existing layer with extra data
void health_sleep_summary_card_destroy(Layer *base_layer);

//! Health sleep summary layer background color getter
GColor health_sleep_summary_card_get_bg_color(Layer *layer);

//! Health sleep summary layer should show select click indicator
bool health_sleep_summary_show_select_indicator(Layer *layer);
