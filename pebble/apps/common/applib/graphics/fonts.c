/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/logging/logging.h>
#include <pbl/util/size.h>

#include <pebble/applib/applib_malloc.h>
#include <pebble/applib/applib_resource.h>
#include <pebble/applib/graphics/fonts.h>
#include <pebble/graphics/fonts/private.h>
#include <pebble/graphics/text/resources.h>
#include <pebble/process_management/app_manager.h>
#include <pebble/resource/language_pack.h>
#include <pebble/resource/resource.h>
#include <pebble/resource/system_resource.h>
#include <pebble/syscalls.h>
#include <resource/resource_ids.auto.h>

APPLIB_TYPE_SIZE(FontInfo, 40, 56);

GFont fonts_get_fallback_font(void) {
  // No font key for the fallback font
  return sys_font_get_system_font(nullptr);
}

GFont fonts_get_system_font(const char *font_key) {
  static const char bitham_alias[] = "RESOURCE_ID_GOTHAM";
  static const char bitham_prefix[] = "RESOURCE_ID_BITHAM";
  static const size_t bitham_alias_len = sizeof(bitham_alias) - 1;
  static const size_t bitham_prefix_len = sizeof(bitham_prefix) - 1;

  GFont res = sys_font_get_system_font(font_key);

  // maybe they wanted a renamed font
  if (nullptr == res && 0 == strncmp(font_key, bitham_alias, bitham_alias_len)) {
    char new_font_key[bitham_prefix_len - bitham_alias_len + strlen(font_key) + 1];
    memcpy(new_font_key, bitham_prefix, bitham_prefix_len);
    strcpy(new_font_key + bitham_prefix_len, font_key + bitham_alias_len);
    // let's try again
    res = sys_font_get_system_font(new_font_key);
  }

  if (nullptr == res) {
    PBL_LOG_DBG("Getting fallback font instead");
    res = fonts_get_fallback_font();
    PBL_ASSERTN(res);
  }

  return res;
}

GFont fonts_load_custom_font(ResHandle handle) {
  GFont res =
      fonts_load_custom_font_system(sys_get_current_resource_num(), (uint32_t)(uintptr_t)handle);
  if (res == nullptr) {
    PBL_LOG_WRN("Getting fallback font instead");
    res = sys_font_get_system_font("RESOURCE_ID_GOTHIC_14");
  }
  return res;
}

GFont fonts_load_custom_font_system(ResAppNum app_num, uint32_t resource_id) {
  if (resource_id == 0) {
    PBL_LOG_ERR("Tried to load a font from a NULL resource");
    return nullptr;
  }

  FontInfo *font_info = applib_type_malloc(FontInfo);
  if (font_info == nullptr) {
    PBL_LOG_ERR("Couldn't malloc space for new font");
    return nullptr;
  }

  bool result =
      text_resources_init_font(app_num, resource_id, 0 /* extended resource */, font_info);

  if (!result) {
    // couldn't init the font
    applib_free(font_info);
    return nullptr;
  }

  return font_info;
}

void fonts_unload_custom_font(GFont font) {
  // fonts_load_custom_font can return gothic 14 if loading their font didn't
  // work for whatever reason. We don't let the app know that it failed, so it makes sense that
  // they'll later try to unload this returned pointer at a later point. We don't actually want
  // to free this, so just no-op.
  if (font == sys_font_get_system_font("RESOURCE_ID_GOTHIC_14")) {
    return;
  }

  FontInfo *font_info = (FontInfo *)font;
  applib_free(font_info);
}

#ifdef CONFIG_SYSTEM_RESOURCES_PACK
static const struct {
  const char *key_name;
  uint8_t height;
} s_emoji_fonts[] = {
  // Keep this sorted in descending order: lookup returns the first entry that fits
  {FONT_KEY_GOTHIC_28_EMOJI, 28},
  {FONT_KEY_GOTHIC_24_EMOJI, 24},
  {FONT_KEY_GOTHIC_18_EMOJI, 18},
  {FONT_KEY_GOTHIC_14_EMOJI, 14},
};

FontInfo *fonts_get_system_emoji_font_for_size(unsigned int font_height) {
  // Pick the largest emoji font that still fits the requested height, skipping any that fails
  // to load so a smaller one can still be used
  for (uint32_t i = 0; i < PBL_ARRAY_SIZE(s_emoji_fonts); i++) {
    if (s_emoji_fonts[i].height <= font_height) {
      FontInfo *font = sys_font_get_system_font(s_emoji_fonts[i].key_name);
      if (font) {
        return font;
      }
    }
  }
  return nullptr;
}
#endif

static_assert(CONFIG_GRAPHICS_TEXT_EXTRA_FONTS == LANGUAGE_PACK_COUNT,
              "System fonts are extended by one font per language pack");

void fonts_reload_font(GFont font) {
  sys_font_reload_font(font);
}

bool fonts_get_extra_font(uint32_t base_resource_id, uint8_t slot, GFont font) {
  return sys_font_get_language_font(base_resource_id, slot, font);
}

uint32_t fonts_get_extra_fonts_generation(void) {
  return atomic_load_explicit(&g_font_language_generation, memory_order_acquire);
}
