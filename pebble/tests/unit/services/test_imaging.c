/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/heap.h>
#include <pbl/kernel/malloc.h>
#include <pbl/pp/session.h>
#include <pbl/pp/transport.h>
#include <pbl/util/math.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/services/imaging.h>
#include <stubs_pbl_malloc.h>

// Stubs & Fakes
///////////////////////////////////////////////////////////

#include <fake_session.h>
#include <fake_sys_work.h>

// imaging.c only needs the row-size rules from the graphics code; provide them here so the test
// controls the expected sizes without pulling in the renderer.
uint16_t gbitmap_format_get_row_size_bytes(int16_t width, GBitmapFormat format) {
  switch (format) {
    case GBitmapFormat1Bit:
      return PBL_DIV_ROUND_UP(width, 32) * 4;
    case GBitmapFormat8Bit:
      return width;
    case GBitmapFormat4BitPalette:
      return PBL_DIV_ROUND_UP(width * 4, 8);
    case GBitmapFormat2BitPalette:
      return PBL_DIV_ROUND_UP(width * 2, 8);
    case GBitmapFormat1BitPalette:
      return PBL_DIV_ROUND_UP(width, 8);
    default:
      return 0;
  }
}

// Delivery capture
///////////////////////////////////////////////////////////

static int s_deliveries;
static int s_will_receives;
static int s_failures;
static uint8_t s_last_token;
static uint8_t s_last_failure_token;
static GBitmap *s_last_bitmap;

struct pbl_heap *pbl_malloc_heap(void) {
  static struct pbl_heap heap;
  return &heap;
}

void pbl_heap_stats(struct pbl_heap *heap, unsigned int *used, unsigned int *free_bytes,
                    unsigned int *max_free) {
  *used = 0;
  *free_bytes = 0;
  *max_free = 64 * 1024;
}

static void prv_free_last_bitmap(void) {
  if (s_last_bitmap) {
    imaging_image_destroy(s_last_bitmap);
    s_last_bitmap = nullptr;
  }
}

static void prv_art_handler(uint8_t token, GBitmap *bitmap) {
  s_deliveries++;
  s_last_token = token;
  prv_free_last_bitmap();
  s_last_bitmap = bitmap;
}

static void prv_will_receive_handler(uint8_t token) {
  s_will_receives++;
}

static void prv_failure_handler(uint8_t token) {
  s_failures++;
  s_last_failure_token = token;
}

static int s_notif_deliveries;

static void prv_notif_handler(uint8_t token, GBitmap *bitmap) {
  s_notif_deliveries++;
  prv_free_last_bitmap();
  s_last_bitmap = bitmap;
}

static uint8_t prv_typed(ImagingImageType type, uint8_t flags) {
  return flags | (type << IMAGING_RESPONSE_FLAG_TYPE_SHIFT);
}

// Helpers
///////////////////////////////////////////////////////////

#define TEST_TOKEN (42)

//! Build an ImageResponse into `out`: header, then (on First) the image header + palette, then
//! `pixel_len` pixel bytes. `chunk_len_field` is what goes on the wire, which tests may set to a
//! lie; pass the real pixel count for well-formed messages.
static size_t prv_build_response(uint8_t *out, uint8_t token, uint8_t flags, uint32_t offset,
                                 uint16_t chunk_len_field, uint16_t width, uint16_t height,
                                 uint8_t format, const uint8_t *palette, uint8_t palette_count,
                                 const uint8_t *pixels, size_t pixel_len) {
  ImagingResponseHeader *hdr = (ImagingResponseHeader *)out;
  *hdr = (ImagingResponseHeader){
    .cmd = ImagingCmdIDResponse,
    .token = token,
    .flags = flags,
    .offset = offset,
    .chunk_len = chunk_len_field,
  };
  uint8_t *cursor = out + sizeof(*hdr);
  if (flags & ImagingResponseFlagFirst) {
    *cursor++ = (uint8_t)(width & 0xff);
    *cursor++ = (uint8_t)(width >> 8);
    *cursor++ = (uint8_t)(height & 0xff);
    *cursor++ = (uint8_t)(height >> 8);
    *cursor++ = format;
    *cursor++ = palette_count;
    if (palette_count) {
      memcpy(cursor, palette, palette_count);
    }
    cursor += palette_count;
  }
  if (pixel_len) {
    memcpy(cursor, pixels, pixel_len);
  }
  cursor += pixel_len;
  return cursor - out;
}

static void prv_receive(const uint8_t *msg, size_t length) {
  imaging_protocol_msg_callback(nullptr, msg, length);
}

//! A well-formed 4x2 4-bpp image: row size 2, total 4 pixel bytes, 3 palette entries.
static const uint8_t s_palette[] = {0xC0, 0xF0, 0xFF};
static const uint8_t s_pixels[] = {0x01, 0x20, 0x12, 0x01};

static void prv_receive_valid_image(uint8_t token) {
  uint8_t buf[64];
  const size_t len = prv_build_response(
      buf, token, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0, sizeof(s_pixels), 4, 2,
      ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, sizeof(s_pixels));
  prv_receive(buf, len);
}

// Tests
///////////////////////////////////////////////////////////

static struct fake_transport *s_transport;

PBL_TEST_SETUP(imaging) {
  fake_comm_session_init();
  s_transport = fake_transport_create(PBL_PP_DESTINATION_SYSTEM, nullptr);
  fake_transport_set_connected(s_transport, true);
  imaging_register_handler(ImagingImageTypeAlbumArt, prv_art_handler);
  imaging_register_transfer_handlers(ImagingImageTypeAlbumArt, prv_will_receive_handler,
                                     prv_failure_handler);
  imaging_register_handler(ImagingImageTypeNotification, prv_notif_handler);
  // Reset any in-flight transfer or latched state left over from a previous test.
  const PebbleCommSessionEvent closed_event = {
    .is_open = false,
    .is_system = true,
  };
  imaging_handle_comm_session_event(&closed_event);
  s_deliveries = 0;
  s_will_receives = 0;
  s_failures = 0;
  s_notif_deliveries = 0;
  s_last_token = 0;
  s_last_failure_token = 0;
  s_last_bitmap = nullptr;
  stub_pbl_malloc_set_should_fail(false);
}

PBL_TEST_TEARDOWN(imaging) {
  prv_free_last_bitmap();
  fake_comm_session_cleanup();
}

PBL_TEST(imaging, single_chunk_image) {
  prv_receive_valid_image(TEST_TOKEN);
  pbl_test_assert_eq(s_will_receives, 1);
  pbl_test_assert_eq(s_failures, 0);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert_eq(s_last_token, TEST_TOKEN);
  pbl_test_assert(s_last_bitmap != nullptr);
  pbl_test_assert_eq(s_last_bitmap->bounds.size.w, 4);
  pbl_test_assert_eq(s_last_bitmap->bounds.size.h, 2);
  pbl_test_assert_eq(s_last_bitmap->row_size_bytes, 2);
  pbl_test_assert_eq(s_last_bitmap->info.format, GBitmapFormat4BitPalette);
  pbl_test_assert(memcmp(s_last_bitmap->addr, s_pixels, sizeof(s_pixels)) == 0);
  pbl_test_assert_eq(((GColor *)s_last_bitmap->palette)[1].argb, s_palette[1]);
}

PBL_TEST(imaging, multi_chunk_image) {
  uint8_t buf[64];
  size_t len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst, 0, 2, 4, 2,
                         ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 2);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
  len = prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagLast, 2, 2, 0, 0, 0, nullptr, 0,
                           s_pixels + 2, 2);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert(s_last_bitmap != nullptr);
  pbl_test_assert(memcmp(s_last_bitmap->addr, s_pixels, sizeof(s_pixels)) == 0);
}

PBL_TEST(imaging, allocation_failure_notifies_and_resets) {
  stub_pbl_malloc_set_should_fail(true);
  prv_receive_valid_image(TEST_TOKEN);
  stub_pbl_malloc_set_should_fail(false);

  pbl_test_assert_eq(s_will_receives, 1);
  pbl_test_assert_eq(s_failures, 1);
  pbl_test_assert_eq(s_last_failure_token, TEST_TOKEN);
  pbl_test_assert_eq(s_deliveries, 0);

  prv_receive_valid_image(TEST_TOKEN + 1);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert_eq(s_last_token, TEST_TOKEN + 1);
}

PBL_TEST(imaging, session_close_mid_transfer_notifies_and_resets) {
  uint8_t buf[64];
  const size_t len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst, 0, 2, 4, 2,
                         ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 2);
  prv_receive(buf, len);
  const PebbleCommSessionEvent closed_event = {
    .is_open = false,
    .is_system = true,
  };
  imaging_handle_comm_session_event(&closed_event);

  pbl_test_assert_eq(s_failures, 1);
  pbl_test_assert_eq(s_last_failure_token, TEST_TOKEN);
  pbl_test_assert_eq(s_deliveries, 0);

  prv_receive_valid_image(TEST_TOKEN + 1);
  pbl_test_assert_eq(s_deliveries, 1);
}

PBL_TEST(imaging, no_image) {
  uint8_t buf[32];
  const size_t len = prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagNoImage, 0, 0, 0, 0, 0,
                                        nullptr, 0, nullptr, 0);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert(s_last_bitmap == nullptr);
}

PBL_TEST(imaging, truncated_header_rejected) {
  uint8_t buf[64];
  prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0,
                     sizeof(s_pixels), 4, 2, ImagingFormat4BitPalette, s_palette, sizeof(s_palette),
                     s_pixels, sizeof(s_pixels));
  // Truncate inside the image header, inside the palette, and inside the response header
  prv_receive(buf, sizeof(ImagingResponseHeader) + 3);
  prv_receive(buf, sizeof(ImagingResponseHeader) + 6 + 1);
  prv_receive(buf, sizeof(ImagingResponseHeader) - 1);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, bad_dimensions_rejected) {
  uint8_t buf[64];
  // Width over the cap
  size_t len = prv_build_response(
      buf, TEST_TOKEN, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0, 4, 301, 2,
      ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 4);
  prv_receive(buf, len);
  // Zero height
  len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0, 4,
                         4, 0, ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 4);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, bad_palette_rejected) {
  uint8_t big_palette[17] = {};
  uint8_t buf[64];
  // More palette entries than a 4-bpp image can have
  size_t len = prv_build_response(
      buf, TEST_TOKEN, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0, 4, 4, 2,
      ImagingFormat4BitPalette, big_palette, sizeof(big_palette), s_pixels, 4);
  prv_receive(buf, len);
  // A palettized format with no palette at all
  len = prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0,
                           4, 4, 2, ImagingFormat4BitPalette, nullptr, 0, s_pixels, 4);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, oversized_image_rejected) {
  uint8_t buf[64];
  // 300x300 8-bit = 90000 bytes, over IMAGING_MAX_BYTES
  const size_t len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0, 4,
                         300, 300, ImagingFormat8BitColor, nullptr, 0, s_pixels, 4);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, non_contiguous_chunk_resets) {
  uint8_t buf[64];
  size_t len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst, 0, 2, 4, 2,
                         ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 2);
  prv_receive(buf, len);
  // Wrong offset: skips a byte
  len = prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagLast, 3, 1, 0, 0, 0, nullptr, 0,
                           s_pixels + 3, 1);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
  pbl_test_assert_eq(s_failures, 1);
  pbl_test_assert_eq(s_last_failure_token, TEST_TOKEN);
  // The transfer was reset: a well-formed follow-up chunk must also be ignored
  len = prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagLast, 2, 2, 0, 0, 0, nullptr, 0,
                           s_pixels + 2, 2);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, lying_chunk_len_resets) {
  uint8_t buf[64];
  size_t len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst, 0, 2, 4, 2,
                         ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 2);
  prv_receive(buf, len);
  // chunk_len claims more pixel bytes than the message carries
  len = prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagLast, 2, 60, 0, 0, 0, nullptr, 0,
                           s_pixels + 2, 2);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, incomplete_transfer_not_delivered) {
  uint8_t buf[64];
  // Last chunk arrives before all pixel bytes were received
  const size_t len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst | ImagingResponseFlagLast, 0, 2,
                         4, 2, ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 2);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, token_mismatch_resets) {
  uint8_t buf[64];
  size_t len =
      prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagFirst, 0, 2, 4, 2,
                         ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 2);
  prv_receive(buf, len);
  // Continuation with a different token must not complete the transfer
  len = prv_build_response(buf, TEST_TOKEN + 1, ImagingResponseFlagLast, 2, 2, 0, 0, 0, nullptr, 0,
                           s_pixels + 2, 2);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
}

PBL_TEST(imaging, unsupported_latches_until_session_close) {
  pbl_test_assert(imaging_is_type_supported(ImagingImageTypeAlbumArt));

  uint8_t buf[32];
  const size_t len = prv_build_response(buf, TEST_TOKEN, ImagingResponseFlagUnsupported, 0, 0, 0, 0,
                                        0, nullptr, 0, nullptr, 0);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert(s_last_bitmap == nullptr);
  pbl_test_assert(!imaging_is_type_supported(ImagingImageTypeAlbumArt));
  // Latching is per type
  pbl_test_assert(imaging_is_type_supported(ImagingImageTypeNotification));

  // Closing the system session clears the latch
  const PebbleCommSessionEvent closed_event = {
    .is_open = false,
    .is_system = true,
  };
  imaging_handle_comm_session_event(&closed_event);
  pbl_test_assert(imaging_is_type_supported(ImagingImageTypeAlbumArt));
}

PBL_TEST(imaging, request_payload_format) {
  pbl_test_assert(
      imaging_request_album_art(7, ImagingFormat4BitPalette, 166, 166, "Title", "Artist"));
  fake_comm_session_process_send_next();
  const uint8_t expected[] = {
    0x01, 7,   0x00, 0x02, 166, 0,   166, 0,   5,   'T', 'i',
    't',  'l', 'e',  6,    'A', 'r', 't', 'i', 's', 't',
  };
  fake_transport_assert_sent(s_transport, 0, 0x35, expected, sizeof(expected));
}

PBL_TEST(imaging, notification_request_payload_format) {
  const Uuid id = UuidMake(0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c,
                           0x0d, 0x0e, 0x0f, 0x10);
  pbl_test_assert(imaging_request_notification_image(9, ImagingFormat4BitPalette, 180, 135, &id));
  fake_comm_session_process_send_next();
  const uint8_t expected[] = {
    0x01, 9,    0x01, 0x02, 180,  0,    135,  0,    0x01, 0x02, 0x03, 0x04,
    0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10,
  };
  fake_transport_assert_sent(s_transport, 0, 0x35, expected, sizeof(expected));
}

PBL_TEST(imaging, response_routed_by_type) {
  uint8_t buf[64];
  const size_t len = prv_build_response(
      buf, TEST_TOKEN,
      prv_typed(ImagingImageTypeNotification, ImagingResponseFlagFirst | ImagingResponseFlagLast),
      0, sizeof(s_pixels), 4, 2, ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels,
      sizeof(s_pixels));
  prv_receive(buf, len);
  pbl_test_assert_eq(s_notif_deliveries, 1);
  pbl_test_assert_eq(s_deliveries, 0);
  pbl_test_assert(s_last_bitmap != nullptr);
}

PBL_TEST(imaging, untyped_response_goes_to_album_art) {
  // A phone that doesn't set the type bits only ever serves album art.
  prv_receive_valid_image(TEST_TOKEN);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert_eq(s_notif_deliveries, 0);
}

PBL_TEST(imaging, interleaved_requests_route_correctly) {
  const Uuid id = UuidMake(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
  pbl_test_assert(
      imaging_request_album_art(7, ImagingFormat4BitPalette, 166, 166, "Title", "Artist"));
  pbl_test_assert(imaging_request_notification_image(9, ImagingFormat4BitPalette, 180, 135, &id));
  // The album art response arrives after the notification request was sent; it must still reach
  // the album art handler.
  prv_receive_valid_image(7);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert_eq(s_notif_deliveries, 0);
}

PBL_TEST(imaging, unsupported_latches_per_type) {
  // A response only ever follows a request, which always checks support first.
  pbl_test_assert(imaging_is_type_supported(ImagingImageTypeNotification));

  uint8_t buf[32];
  const size_t len = prv_build_response(
      buf, TEST_TOKEN, prv_typed(ImagingImageTypeNotification, ImagingResponseFlagUnsupported), 0,
      0, 0, 0, 0, nullptr, 0, nullptr, 0);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_notif_deliveries, 1);
  pbl_test_assert(!imaging_is_type_supported(ImagingImageTypeNotification));
  pbl_test_assert(imaging_is_type_supported(ImagingImageTypeAlbumArt));
}

PBL_TEST(imaging, concurrent_transfers_of_different_types) {
  uint8_t buf[64];
  size_t len =
      prv_build_response(buf, 7, ImagingResponseFlagFirst, 0, 2, 4, 2, ImagingFormat4BitPalette,
                         s_palette, sizeof(s_palette), s_pixels, 2);
  prv_receive(buf, len);
  // A notification image arrives in the middle of the album art
  len = prv_build_response(
      buf, 9,
      prv_typed(ImagingImageTypeNotification, ImagingResponseFlagFirst | ImagingResponseFlagLast),
      0, sizeof(s_pixels), 4, 2, ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels,
      sizeof(s_pixels));
  prv_receive(buf, len);
  pbl_test_assert_eq(s_notif_deliveries, 1);

  len = prv_build_response(buf, 7, ImagingResponseFlagLast, 2, 2, 0, 0, 0, nullptr, 0, s_pixels + 2,
                           2);
  prv_receive(buf, len);
  pbl_test_assert_eq(s_failures, 0);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert(memcmp(s_last_bitmap->addr, s_pixels, sizeof(s_pixels)) == 0);
}

PBL_TEST(imaging, chat_payload) {
  Uuid id = {.byte0 = 1, .byte15 = 16};
  pbl_pp_session_set_capabilities(pbl_pp_session_get_system(), PBL_PP_CAP_IMAGING);
  pbl_test_assert(
      !imaging_request_chat(ImagingImageTypeChatAvatar, 1, ImagingFormat8BitColor, 32, 32, &id, 0));
  pbl_pp_session_set_capabilities(pbl_pp_session_get_system(),
                                  PBL_PP_CAP_IMAGING | PBL_PP_CAP_CHAT_HISTORY);
  pbl_test_assert(imaging_request_chat(ImagingImageTypeChatPhoto, 7, ImagingFormat4BitPalette, 128,
                                       100, &id, 4));
  fake_comm_session_process_send_next();
  const uint8_t expected[25] = {1, 7, 3, 2, 128, 0, 100, 0, 1, [23] = 16, 4};
  fake_transport_assert_sent(s_transport, 0, 0x35, expected, sizeof(expected));
  pbl_test_assert(!imaging_request_chat(ImagingImageTypeChatPhoto, 7, ImagingFormat4BitPalette, 128,
                                        100, &id, 5));
}

PBL_TEST(imaging, late_chat_reply_cannot_interrupt_new_photo) {
  struct pbl_pp_session *session = pbl_pp_session_get_system();
  pbl_pp_session_set_capabilities(session, PBL_PP_CAP_IMAGING | PBL_PP_CAP_CHAT_HISTORY);
  ImagingImageType type = ImagingImageTypeChatPhoto;
  imaging_register_handler(type, prv_art_handler);
  Uuid id = {};
  pbl_test_assert(imaging_request_chat(type, 2, ImagingFormat4BitPalette, 4, 2, &id, 1));
  fake_comm_session_process_send_next();
  uint8_t buf[64];
  size_t len =
      prv_build_response(buf, 2, prv_typed(type, ImagingResponseFlagFirst), 0, 2, 4, 2,
                         ImagingFormat4BitPalette, s_palette, sizeof(s_palette), s_pixels, 2);
  imaging_protocol_msg_callback(session, buf, len);
  len = prv_build_response(buf, 1, prv_typed(type, ImagingResponseFlagNoImage), 0, 0, 0, 0, 0,
                           nullptr, 0, nullptr, 0);
  imaging_protocol_msg_callback(session, buf, len);
  pbl_test_assert_eq(s_deliveries, 0);
  len = prv_build_response(buf, 2, prv_typed(type, ImagingResponseFlagLast), 2, 2, 0, 0, 0, nullptr,
                           0, s_pixels + 2, 2);
  imaging_protocol_msg_callback(session, buf, len);
  pbl_test_assert_eq(s_deliveries, 1);
  pbl_test_assert(s_last_bitmap);
  imaging_register_handler(type, nullptr);
}
