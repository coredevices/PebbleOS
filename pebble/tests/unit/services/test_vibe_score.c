/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/drivers/haptics.h>

#include <pbl_test.h>
#include <pebble/services/vibes/vibe_score.h>

// stub

void sys_vibe_pattern_trigger_start(void) {
}
ResAppNum sys_get_current_resource_num(void) {
  return 0;
}

const uint8_t *sys_resource_read_only_bytes(ResAppNum app_num, uint32_t resource_id,
                                            size_t *num_bytes_out) {
  return nullptr;
}

const struct pbl_haptics *const HAPTICS = nullptr;

int8_t pbl_haptics_get_braking_strength(const struct pbl_haptics *vibe) {
  return -100;
}

// fake
typedef struct VibeStep {
  uint32_t duration_ms;
  int strength;
} VibeStep;

static VibeStep s_vibe_queue[256];
static int s_vibe_queue_index;
bool sys_vibe_pattern_enqueue_step_raw(uint32_t duration_ms, int32_t strength) {
  s_vibe_queue[s_vibe_queue_index] = (VibeStep){.duration_ms = duration_ms, .strength = strength};
  s_vibe_queue_index++;
  return true;
}

static uint8_t *s_resource_buffer;
static size_t s_resource_buffer_size;
size_t sys_resource_load_range(ResAppNum app_num, uint32_t id, uint32_t start_bytes,
                               uint8_t *buffer, size_t num_bytes) {
  memcpy(buffer, s_resource_buffer + start_bytes, num_bytes);
  return num_bytes;
}
size_t sys_resource_size(ResAppNum app_num, uint32_t id) {
  return s_resource_buffer_size;
}

// helpers

// unit test code
PBL_TEST_SETUP(vibe_score) {
  s_vibe_queue_index = 0;
}

PBL_TEST_TEARDOWN(vibe_score) {
}

PBL_TEST(vibe_score, double_pulse) {
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    18,
    0, // attr_list_size
    2, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    8,
    0, // struct pbl_generic_attr.length
    15,
    0,   // VibeNote.vibe_duration_ms
    9,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    100,
    0, // VibeNote.vibe_duration_ms
    0, // VibeNote.brake_duration_ms
    0, // VibeNote.strength
    VibeAttributeId_Pattern,
    3,
    0, // struct pbl_generic_attr.length
    0,
    1,
    0
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  VibeScore *score = vibe_score_create_with_resource_system(0, 0);
  pbl_test_assert(score);
  vibe_score_do_vibe(score);
  vibe_score_destroy(score);

  pbl_test_assert_eq(s_vibe_queue_index, 5);
  pbl_test_assert_eq(s_vibe_queue[0].duration_ms, 15);
  pbl_test_assert_eq(s_vibe_queue[0].strength, 100);
  pbl_test_assert_eq(s_vibe_queue[1].duration_ms, 9);
  pbl_test_assert_eq(s_vibe_queue[1].strength, -100);
  pbl_test_assert_eq(s_vibe_queue[2].duration_ms, 100);
  pbl_test_assert_eq(s_vibe_queue[2].strength, 0);
  pbl_test_assert_eq(s_vibe_queue[3].duration_ms, 15);
  pbl_test_assert_eq(s_vibe_queue[3].strength, 100);
  pbl_test_assert_eq(s_vibe_queue[4].duration_ms, 9);
  pbl_test_assert_eq(s_vibe_queue[4].strength, -100);
}

PBL_TEST(vibe_score, repeat_delay_is_valid) {
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    23,
    0, // attr_list_size
    3, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    8,
    0, // struct pbl_generic_attr.length
    15,
    0,   // VibeNote.vibe_duration_ms
    9,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    100,
    0, // VibeNote.vibe_duration_ms
    0, // VibeNote.brake_duration_ms
    0, // VibeNote.strength
    VibeAttributeId_Pattern,
    3,
    0, // struct pbl_generic_attr.length
    0,
    1,
    0,
    VibeAttributeId_RepeatDelay,
    2,
    0, // struct pbl_generic_attr.length (2 bytes for a uint16)
    12,
    12 // repeat_delay value
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  VibeScore *score = vibe_score_create_with_resource_system(0, 0);
  pbl_test_assert(score);
  vibe_score_destroy(score);
}

PBL_TEST(vibe_score, repeat_delay_lpm_alarm_is_valid) {
  // 50s repeat delay, as used by the LPM alarm score
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    23,
    0, // attr_list_size
    3, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    8,
    0, // struct pbl_generic_attr.length
    15,
    0,   // VibeNote.vibe_duration_ms
    9,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    100,
    0, // VibeNote.vibe_duration_ms
    0, // VibeNote.brake_duration_ms
    0, // VibeNote.strength
    VibeAttributeId_Pattern,
    3,
    0, // struct pbl_generic_attr.length
    0,
    1,
    0,
    VibeAttributeId_RepeatDelay,
    2,
    0, // struct pbl_generic_attr.length (2 bytes for a uint16)
    0x50,
    0xC3 // repeat_delay value (50000)
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  VibeScore *score = vibe_score_create_with_resource_system(0, 0);
  pbl_test_assert(score);
  pbl_test_assert_eq(vibe_score_get_repeat_delay_ms(score), 50000);
  vibe_score_destroy(score);
}

PBL_TEST(vibe_score, repeat_delay_too_long_is_invalid) {
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    23,
    0, // attr_list_size
    3, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    8,
    0, // struct pbl_generic_attr.length
    15,
    0,   // VibeNote.vibe_duration_ms
    9,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    100,
    0, // VibeNote.vibe_duration_ms
    0, // VibeNote.brake_duration_ms
    0, // VibeNote.strength
    VibeAttributeId_Pattern,
    3,
    0, // struct pbl_generic_attr.length
    0,
    1,
    0,
    VibeAttributeId_RepeatDelay,
    2,
    0, // struct pbl_generic_attr.length (2 bytes for a uint16)
    0x61,
    0xEA // repeat_delay value (60001, above the cap)
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  pbl_test_assert(vibe_score_create_with_resource_system(0, 0) == nullptr);
}

PBL_TEST(vibe_score, test_get_duration_ms) {
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    18,
    0, // attr_list_size
    2, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    8,
    0, // struct pbl_generic_attr.length
    200,
    0,   // VibeNote.vibe_duration_ms
    1,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    150,
    0, // VibeNote.vibe_duration_ms
    0, // VibeNote.brake_duration_ms
    0, // VibeNote.strength
    VibeAttributeId_Pattern,
    3,
    0, // struct pbl_generic_attr.length
    0,
    1,
    0
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  VibeScore *score = vibe_score_create_with_resource_system(0, 0);
  pbl_test_assert(score);
  pbl_test_assert_eq(vibe_score_get_duration_ms(score), (201 + 150 + 201));
  vibe_score_destroy(score);
}

PBL_TEST(vibe_score, test_get_repeat_delay_ms_custom_delay) {
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    23,
    0, // attr_list_size
    3, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    8,
    0, // struct pbl_generic_attr.length
    200,
    0,   // VibeNote.vibe_duration_ms
    1,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    150,
    0, // VibeNote.vibe_duration_ms
    0, // VibeNote.brake_duration_ms
    0, // VibeNote.strength
    VibeAttributeId_Pattern,
    3,
    0, // struct pbl_generic_attr.length
    0,
    1,
    0,
    VibeAttributeId_RepeatDelay,
    2,
    0, // length, in bytes (2 for a uint16)
    87,
    4 // 1111 ms
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  VibeScore *score = vibe_score_create_with_resource_system(0, 0);
  pbl_test_assert(score);
  pbl_test_assert_eq(vibe_score_get_repeat_delay_ms(score), 1111);
  vibe_score_destroy(score);
}

PBL_TEST(vibe_score, test_get_repeat_delay_ms_default_delay) {
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    18,
    0, // attr_list_size
    2, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    8,
    0, // struct pbl_generic_attr.length
    200,
    0,   // VibeNote.vibe_duration_ms
    1,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    150,
    0, // VibeNote.vibe_duration_ms
    0, // VibeNote.brake_duration_ms
    0, // VibeNote.strength
    VibeAttributeId_Pattern,
    3,
    0, // struct pbl_generic_attr.length
    0,
    1,
    0
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  VibeScore *score = vibe_score_create_with_resource_system(0, 0);
  pbl_test_assert(score);
  pbl_test_assert_eq(vibe_score_get_repeat_delay_ms(score), 0);
  vibe_score_destroy(score);
}

PBL_TEST(vibe_score, test_bad_attr_size) {
  uint8_t buffer[] = {
    'V',
    'I',
    'B',
    'E', // FourCC
    1,
    0, // version
    0,
    0,
    0,
    0, // reserved bytes
    11,
    0, // attr_list_size (right value is 12)
    2, // struct pbl_generic_attr_list.num_attributes
    VibeAttributeId_Notes,
    4,
    0, // struct pbl_generic_attr.length
    1,
    0,   // VibeNote.vibe_duration_ms
    1,   // VibeNote.brake_duration_ms
    100, // VibeNote.strength
    VibeAttributeId_Pattern,
    1,
    0, // struct pbl_generic_attr.length
    0
  };
  s_resource_buffer = buffer;
  s_resource_buffer_size = sizeof(buffer);
  VibeScore *score = vibe_score_create_with_resource_system(0, 0);
  pbl_test_assert(!score);
}

PBL_TEST(vibe_score, get_duration_returns_zero_for_null_score) {
  pbl_test_assert_eq(vibe_score_get_duration_ms(nullptr), 0);
}

PBL_TEST(vibe_score, get_repeat_delay_returns_zero_for_null_score) {
  pbl_test_assert_eq(vibe_score_get_repeat_delay_ms(nullptr), 0);
}
