/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/display.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>
#include <pbl/util/byteorder.h>

#include <pebble/applib/graphics/framebuffer.h>
#include <pebble/core/event_loop.h>
#include <pebble/services/compositor/compositor.h>

PBL_LOG_MODULE_DECLARE(service_compositor, CONFIG_SERVICE_COMPOSITOR_LOG_LEVEL);

#define FAST_LINK_TIMEOUT_S 5

static struct pbl_bt_responsiveness_req s_response_time_req;

static bool s_screenshot_in_progress = false;

typedef enum {
  SCREENSHOT_OK = 0,
  SCREENSHOT_MALFORMED_COMMAND = 1,
  SCREENSHOT_OOM_ERROR = 2,
  SCREENSHOT_ALREADY_IN_PROGRESS = 3,
} ScreenshotResponse;

typedef struct FrameBufferState {
  FrameBuffer *fb;
  uint32_t row;
  uint32_t col;
  uint32_t width;
  uint32_t height;
} FrameBufferState;

typedef struct ScreenshotState {
  struct pbl_pp_session *session;
  FrameBufferState framebuffer;
  bool sent_header;
} ScreenshotState;
static ScreenshotState s_screenshot_state;

typedef struct PBL_PACKED {
  uint8_t response_code;
  uint32_t version;
  uint32_t width;
  uint32_t height;
} ScreenshotHeader;

typedef struct ScreenshotErrorResponseData {
  struct pbl_pp_session *session;
  ScreenshotHeader header;
} ScreenshotErrorResponseData;

static void prv_send_error_response(struct pbl_pp_session *session, uint8_t response) {
  ScreenshotErrorResponseData error_response = (ScreenshotErrorResponseData){
    .session = session,
    .header = {
      .response_code = response,
      .version = pbl_cpu_to_be32(1),
      .width = pbl_cpu_to_be32(0),
      .height = pbl_cpu_to_be32(0),
    },
  };

  pbl_pp_send(error_response.session, PBL_PP_ENDPOINT_SCREENSHOT,
              (const uint8_t *)&error_response.header, sizeof(error_response.header),
              PBL_PP_DEFAULT_TIMEOUT_MS);
}

static void prv_finish(ScreenshotState *state) {
  pbl_pp_session_set_responsiveness(state->session, &s_response_time_req, PBL_BT_RESPONSE_TIME_MAX,
                                    0);
  compositor_unfreeze();
  s_screenshot_in_progress = false;
}

static void prv_request_fast_connection(struct pbl_pp_session *session) {
  pbl_pp_session_set_responsiveness(session, &s_response_time_req, PBL_BT_RESPONSE_TIME_MIN,
                                    FAST_LINK_TIMEOUT_S);
}

static uint32_t prv_framebuffer_next_chunk(FrameBufferState *restrict state,
                                           uint32_t max_chunk_bytes, uint8_t *output_buffer) {
  const uint32_t bytes_per_row = CONFIG_SCREEN_COLOR_DEPTH_BITS * PBL_DISPLAY_WIDTH / 8;
  const uint32_t cols_per_byte = PBL_DISPLAY_WIDTH / bytes_per_row;

  uint32_t remaining_chunk_bytes = max_chunk_bytes;
  uint8_t *output_buffer_with_offset = output_buffer;

  while (remaining_chunk_bytes > 0 && state->row < state->height) {
    const uint8_t *restrict framebuffer_row_data =
        (uint8_t *)framebuffer_get_line(state->fb, state->row);
    const uint16_t framebuffer_current_column = state->col / cols_per_byte;
    uint16_t remaining_framebuffer_row_bytes = bytes_per_row - framebuffer_current_column;
    const bool framebuffer_row_is_larger_than_chunk =
        (remaining_framebuffer_row_bytes > remaining_chunk_bytes);
    if (framebuffer_row_is_larger_than_chunk) {
      remaining_framebuffer_row_bytes = remaining_chunk_bytes;
    }

#if PBL_ROUND
    const size_t framebuffer_row_min_pixel = pbl_display_round_inset(DISPLAY, state->row);
    const size_t framebuffer_row_max_pixel = PBL_DISPLAY_WIDTH - 1 - framebuffer_row_min_pixel;
    for (uint32_t i = 0; i < remaining_framebuffer_row_bytes; i++) {
      const uint32_t i_with_offset = i + framebuffer_current_column;
      if (PBL_IN_RANGE(i_with_offset, framebuffer_row_min_pixel, framebuffer_row_max_pixel)) {
        output_buffer_with_offset[i] = framebuffer_row_data[i_with_offset];
      } else {
        output_buffer_with_offset[i] = GColorClear.argb;
      }
    }
#else
    memcpy(output_buffer_with_offset, framebuffer_row_data + framebuffer_current_column,
           remaining_framebuffer_row_bytes);
#endif
    if (framebuffer_row_is_larger_than_chunk) {
      state->col = remaining_chunk_bytes * cols_per_byte;
    } else {
      state->col = 0;
      state->row++;
    }

    remaining_chunk_bytes -= remaining_framebuffer_row_bytes;
    output_buffer_with_offset += remaining_framebuffer_row_bytes;
  }

  return max_chunk_bytes - remaining_chunk_bytes;
}

void screenshot_send_next_chunk(void *raw_state) {
  ScreenshotState *state = (ScreenshotState *)raw_state;

  struct pbl_pp_session *session = state->session;
  uint32_t max_buf_len = pbl_pp_send_buffer_max_payload(session);
  uint32_t session_len = 0;
  if (!state->sent_header) {
    max_buf_len -= sizeof(ScreenshotHeader);
    session_len += sizeof(ScreenshotHeader);
  }

  void *buffer = pbl_zalloc(max_buf_len);
  if (!buffer) {
    PBL_LOG_WRN("Screenshot aborted, OOM.");
    prv_send_error_response(session, SCREENSHOT_OOM_ERROR);
    prv_finish(state);
    return;
  }
  uint32_t len = prv_framebuffer_next_chunk(&state->framebuffer, max_buf_len, buffer);
  session_len += len;

  if (len == 0) {
    pbl_free(buffer);
    prv_finish(state);
    return;
  }

  struct pbl_pp_send_buffer *sb;
  if (max_buf_len == 0 /* disconnected */ ||
      !(sb = pbl_pp_send_buffer_begin_bulk(session, PBL_PP_ENDPOINT_SCREENSHOT, session_len,
                                           PBL_PP_DEFAULT_TIMEOUT_MS))) {
    PBL_LOG_WRN("Terminating screenshot send early: %" PRIu32, max_buf_len);
    prv_finish(state);
    return;
  }

  if (state->sent_header) {
    pbl_pp_send_buffer_write(sb, buffer, len);
  } else {
    const ScreenshotHeader header = (const ScreenshotHeader){
      .response_code = SCREENSHOT_OK,
#if CONFIG_SCREEN_COLOR_DEPTH_BITS == 1
      .version = pbl_cpu_to_be32(1),
#elif CONFIG_SCREEN_COLOR_DEPTH_BITS == 8
      .version = pbl_cpu_to_be32(2),
#else
#warning "Need CONFIG_SCREEN_COLOR_DEPTH_BITS for screenshot version."
#endif
      .width = pbl_cpu_to_be32(state->framebuffer.width),
      .height = pbl_cpu_to_be32(state->framebuffer.height),
    };
    pbl_pp_send_buffer_write(sb, (const uint8_t *)&header, sizeof(header));
    // Fill the rest of this packet with image data.
    pbl_pp_send_buffer_write(sb, buffer, len);

    state->sent_header = true;
  }
  pbl_pp_send_buffer_end(sb);

  pbl_free(buffer);

  prv_request_fast_connection(session);

  pbl_sys_work_call(screenshot_send_next_chunk, state);
}

static void prv_frozen_cb(void *data) {
  pbl_sys_work_call(screenshot_send_next_chunk, data);
}

[[maybe_unused]] static void screenshot_protocol_msg_callback(struct pbl_pp_session *session,
                                                              const uint8_t *msg_data,
                                                              size_t msg_len) {
  uint8_t sub_command = msg_data[0];
  if (sub_command != 0x00) {
    PBL_LOG_ERR("first byte can't be %u", sub_command);
    prv_send_error_response(session, SCREENSHOT_MALFORMED_COMMAND);
    return;
  }

  if (s_screenshot_in_progress) {
    PBL_LOG_ERR("Screenshot already in progress.");
    // Use a low timeout, if we are already in screenshot_send_next_chunk with the send buffer
    // locked, then this would block for a long time, causing the comm_protocol_dispatch_message()'s
    // 150ms max timeout to trip.
    prv_send_error_response(session, SCREENSHOT_ALREADY_IN_PROGRESS);
    return;
  }
  s_screenshot_in_progress = true;

  prv_request_fast_connection(session);

  s_screenshot_state = (ScreenshotState){
    .session = session,
    .framebuffer =
        (FrameBufferState){
          .fb = compositor_get_framebuffer(),
          .row = 0,
          .col = 0,
          .width = PBL_DISPLAY_WIDTH,
          .height = PBL_DISPLAY_HEIGHT,
        },
    .sent_header = false,
  };

  compositor_freeze(prv_frozen_cb, &s_screenshot_state);
}

#ifdef CONFIG_SERVICE_COMPOSITOR_SCREENSHOT_ENDPOINT
PBL_PP_ENDPOINT_DEFINE(PBL_PP_ENDPOINT_SCREENSHOT, screenshot_protocol_msg_callback);
#endif
