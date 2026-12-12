/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pebble/applib/ui/click.h>
#include <pebble/observers/observers.h>

struct button_event {
  ButtonId id;
  bool down;
  //! Kept from the app: a modal, the watchface or a compositor animation has the buttons.
  bool app_masked;
};

//! Button presses and releases once Main handled them, data packs a struct button_event.
OBSERVERS_DECLARE(button_observers);

static inline void *button_event_pack(struct button_event e) {
  return (void *)(uintptr_t)(e.id | ((uint32_t)e.down << 8) | ((uint32_t)e.app_masked << 9));
}

static inline struct button_event button_event_unpack(void *data) {
  const uint32_t v = (uint32_t)(uintptr_t)data;
  return (struct button_event){
    .id = (ButtonId)(v & 0xff),
    .down = (v >> 8) & 1,
    .app_masked = (v >> 9) & 1,
  };
}

//! Input key code that acts as a button.
uint16_t input_buttons_code(ButtonId id);

//! Starts turning key events into button events. Keys are tracked from boot, but a press made
//! during boot, such as the one that turned the watch on, must not reach the event queue.
void input_buttons_enable(void);

//! Swaps up and down while the watch is rotated by 180 degrees.
void input_buttons_set_rotated(bool rotated);

//! Bitmask of the pressed buttons, bit n for ButtonId n.
uint8_t input_buttons_get_state(void);
