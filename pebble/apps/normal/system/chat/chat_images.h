/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "chat_view.h"

// On Flint, received images would occupy the kernel heap used by Bluetooth.
#ifdef CONFIG_PLATFORM_FLINT
static inline void chat_images_init(Layer *layer) {
}
static inline void chat_images_deinit(void) {
}
static inline void chat_images_clear(void) {
}
static inline void chat_images_begin_frame(void) {
}
static inline GBitmap *chat_image(const Uuid *id, bool avatar, uint32_t hash, uint8_t index,
                                  GSize size) {
  return nullptr;
}
#else
void chat_images_init(Layer *layer);
void chat_images_deinit(void);
void chat_images_clear(void);
void chat_images_begin_frame(void);
GBitmap *chat_image(const Uuid *id, bool avatar, uint32_t hash, uint8_t index, GSize size);
#endif
