/* SPDX-FileCopyrightText: 2026 Justin Mitchell */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pebble/graphics/text/resources.h>

bool freeink__init(FontResource *base);
bool freeink__owns(const FontResource *res);
Codepoint freeink__compose(const FontResource *base, Codepoint letter, Codepoint mark);
const GlyphData *freeink__get_glyph(FontCache *cache, const FontResource *base, Codepoint cp,
                                    bool bitmap);
