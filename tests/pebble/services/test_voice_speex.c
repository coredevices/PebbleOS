/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/scratch.h>

#include <clar.h>
#include <fake_mutex.h>
#include <fake_ram.h>
#include <pebble/services/voice/voice_speex.h>
#include <stubs_logging.h>

// The encoder state lives on the kernel heap
#define SCRATCH_STACK_BYTES 3000

static int s_kernel_allocations;
static uint8_t *s_scratch_stack;

void *pbl_zalloc_check(size_t bytes) {
  void *ptr = calloc(1, bytes);

  s_kernel_allocations++;
  if (bytes == SCRATCH_STACK_BYTES) {
    s_scratch_stack = ptr;
  }
  return ptr;
}

void *pbl_realloc(void *ptr, size_t bytes) {
  if (!ptr) {
    s_kernel_allocations++;
  }
  return realloc(ptr, bytes);
}

void pbl_free(void *ptr) {
  if (ptr) {
    s_kernel_allocations--;
  }
  free(ptr);
}

static unsigned int prv_allocations(void) {
  return fake_ram_allocations();
}

static void prv_fill_frame(int16_t *frame, int n) {
  for (int i = 0; i < n; ++i) {
    frame[i] = (i % 40 < 20) ? 1000 : -1000;
  }
}

void test_voice_speex__cleanup(void) {
  cl_assert(!voice_speex_is_initialized());
  cl_assert_equal_i(prv_allocations(), 0);
  cl_assert_equal_i(s_kernel_allocations, 0);
  cl_assert_equal_i(fake_ram_allocations(), 0);
  fake_mutex_assert_all_unlocked();
}

void test_voice_speex__last_reference_frees_everything(void) {
  cl_assert(voice_speex_init());
  // The frame and bits buffers are in the volatile heap, the encoder state on the kernel heap
  const unsigned int allocations = prv_allocations();
  cl_assert_equal_i(allocations, 2);
  cl_assert(s_kernel_allocations > 0);
  cl_assert(fake_ram_allocations() > 0);

  cl_assert(voice_speex_init());
  cl_assert_equal_i(prv_allocations(), allocations);

  voice_speex_deinit();
  cl_assert(voice_speex_is_initialized());
  cl_assert_equal_i(prv_allocations(), allocations);
  cl_assert(fake_ram_allocations() > 0);

  voice_speex_deinit();
  cl_assert(!voice_speex_is_initialized());
}

void test_voice_speex__encodes_session_after_session(void) {
  for (int session = 0; session < 3; ++session) {
    cl_assert(voice_speex_init());
    // The microphone ring shares the heap with the encoder
    void *mic_ring = pbl_scratch_malloc(10240);
    cl_assert(mic_ring);

    const int frame_size = voice_speex_get_frame_size();
    cl_assert_equal_i(frame_size, 320);
    int16_t *frame = voice_speex_get_frame_buffer();
    prv_fill_frame(frame, frame_size);
    uint8_t encoded[200];
    cl_assert(voice_speex_encode_frame(frame, encoded, sizeof(encoded)) > 0);

    voice_speex_deinit();
    cl_assert(fake_ram_allocations() > 0);
    pbl_scratch_free(mic_ring);
    cl_assert_equal_i(fake_ram_allocations(), 0);
  }
}

void test_voice_speex__scratch_stack_holds_the_encoder(void) {
  s_scratch_stack = nullptr;
  cl_assert(voice_speex_init());
  cl_assert(s_scratch_stack);
  memset(s_scratch_stack, 0xa5, SCRATCH_STACK_BYTES);

  const int frame_size = voice_speex_get_frame_size();
  int16_t *frame = voice_speex_get_frame_buffer();
  uint8_t encoded[200];
  for (int i = 0; i < 50; ++i) {
    prv_fill_frame(frame, frame_size);
    cl_assert(voice_speex_encode_frame(frame, encoded, sizeof(encoded)) > 0);
  }

  int used = SCRATCH_STACK_BYTES;
  while (used > 0 && s_scratch_stack[used - 1] == 0xa5) {
    used--;
  }
  cl_assert(used > 0);
  cl_assert(used <= SCRATCH_STACK_BYTES - 256);

  voice_speex_deinit();
}
