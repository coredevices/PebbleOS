/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <pbl/wire/wire.h>

#include <pebble/core/pebble_tasks.h>
#include <pebble/graphics/ui/click.h>

struct button_event {
  ButtonId id;
  bool down;
};

//! Button presses and releases once Main handled them, data packs a struct button_event. The app
//! gets the ones no modal, watchface or compositor animation keeps.
PBL_WIRE_CHANNEL_DECLARE(button_chan);

static inline void *button_event_pack(struct button_event e) {
  return (void *)(uintptr_t)(e.id | ((uint32_t)e.down << 8));
}

static inline struct button_event button_event_unpack(void *data) {
  const uint32_t v = (uint32_t)(uintptr_t)data;
  return (struct button_event){
    .id = (ButtonId)(v & 0xff),
    .down = (v >> 8) & 1,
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
