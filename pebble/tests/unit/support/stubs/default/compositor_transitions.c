/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/services/compositor/compositor_transitions.h>

const CompositorTransition *PBL_WEAK compositor_slide_transition_timeline_get(
    bool timeline_is_future, bool timeline_is_destination, bool timeline_is_empty) {
  return nullptr;
}

const CompositorTransition *PBL_WEAK
compositor_dot_transition_timeline_get(bool timeline_is_future, bool timeline_is_destination) {
  return nullptr;
}
