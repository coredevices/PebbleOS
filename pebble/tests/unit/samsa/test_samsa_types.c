/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl_test.h>
#include <pebble/applib/graphics/gtypes.h>
#include <pebble/applib/legacy2/ui/animation_legacy2.h>
#include <pebble/applib/legacy2/ui/property_animation_legacy2.h>
#include <samsa_runtime.h>

// Guest addresses
///////////////////////////////////////////////////////////

// An app address is 0x1000 plus the index of a host object here
static uint8_t s_objects[8];
#define GUEST(i) (0x1000u + (i))

void *samsa_g2h(uint32_t guest) {
  return guest ? &s_objects[guest - 0x1000u] : NULL;
}

uint32_t samsa_h2g(const void *host) {
  return host ? GUEST((const uint8_t *)host - s_objects) : 0;
}

// Implementations and handlers have their own tables
static const SamsaType s_implementation_type;
static const SamsaType s_property_implementation_type;
const SamsaType *const g_samsa_type_AnimationLegacy2Implementation = &s_implementation_type;
const SamsaType *const g_samsa_type_PropertyAnimationLegacy2Implementation =
    &s_property_implementation_type;

static AnimationLegacy2Implementation s_implementation;
static const SamsaType *s_obj_in_type;

void *samsa_obj_in_soft(uint32_t guest, const SamsaType *type) {
  s_obj_in_type = type;
  return guest == 0x2000 ? &s_implementation : NULL;
}

uint32_t samsa_obj_guest_of(void *host, const SamsaType *type) {
  return host == &s_implementation ? 0x2000 : 0;
}

static void prv_started(AnimationLegacy2 *animation, void *context) {
}

static void prv_stopped(AnimationLegacy2 *animation, bool finished, void *context) {
}

void *samsa_cb_get_AnimationLegacy2StartedHandler(uint32_t guest_fn) {
  return guest_fn == 0x3001 ? (void *)prv_started : NULL;
}

void *samsa_cb_get_AnimationLegacy2StoppedHandler(uint32_t guest_fn) {
  return guest_fn == 0x3003 ? (void *)prv_stopped : NULL;
}

uint32_t samsa_cb_to_guest(void *host_fn) {
  return host_fn == (void *)prv_started ? 0x3001 : host_fn == (void *)prv_stopped ? 0x3003 : 0;
}

// Helpers
///////////////////////////////////////////////////////////

static void prv_wr16(uint8_t *g, size_t at, uint16_t v) {
  memcpy(g + at, &v, sizeof(v));
}

static void prv_wr32(uint8_t *g, size_t at, uint32_t v) {
  samsa_wr32(g + at, v);
}

static void prv_wr_grect(uint8_t *g, size_t at, GRect r) {
  memcpy(g + at, &r, sizeof(r));
}

// Tests
///////////////////////////////////////////////////////////

PBL_TEST(samsa_types, gbitmap) {
  const SamsaType *t = &g_samsa_gbitmap_type;
  pbl_test_assert_str_eq(t->name, "GBitmap");
  pbl_test_assert_eq(t->guest_size, 24);
  pbl_test_assert_eq(t->host_size, sizeof(GBitmap));

  uint8_t g[24];
  memset(g, 0, sizeof(g));
  prv_wr32(g, 0, GUEST(2));
  prv_wr16(g, 4, 48);
  prv_wr16(g, 6, 0x1234);
  prv_wr_grect(g, 8, GRect(1, 2, 30, 40));
  prv_wr32(g, 16, GUEST(5));
  prv_wr32(g, 20, (uint32_t)-7);

  GBitmap b;
  memset(&b, 0xAA, sizeof(b));
  t->g2h(g, &b);
  pbl_test_assert_ptr_eq(b.addr, &s_objects[2]);
  pbl_test_assert_eq(b.row_size_bytes, 48);
  pbl_test_assert_eq(b.info_flags, 0x1234);
  pbl_test_assert(grect_equal(&b.bounds, &GRect(1, 2, 30, 40)));
  pbl_test_assert_ptr_eq(b.palette, &s_objects[5]);
  pbl_test_assert_eq(b.padding, -7);

  uint8_t back[24];
  memset(back, 0x55, sizeof(back));
  t->h2g(&b, back);
  pbl_test_assert_mem_eq(back, g, sizeof(g));

  // no data, no palette
  b.addr = NULL;
  b.palette = NULL;
  t->h2g(&b, back);
  pbl_test_assert_eq(samsa_rd32(back), 0);
  pbl_test_assert_eq(samsa_rd32(back + 16), 0);
}

static void prv_fill_animation(uint8_t *g) {
  prv_wr32(g, 0, GUEST(1));
  prv_wr32(g, 4, GUEST(3));
  prv_wr32(g, 8, 0x2000);
  prv_wr32(g, 12, 0x3001);
  prv_wr32(g, 16, 0x3003);
  prv_wr32(g, 20, GUEST(4));
  prv_wr32(g, 24, 123456);
  prv_wr32(g, 28, 250);
  prv_wr32(g, 32, 1000);
  // custom curve, completed, curve 5
  prv_wr32(g, 36, (0xABCDEu << 4) | (1u << 3) | 5u);
}

static void prv_check_animation(const AnimationLegacy2 *a) {
  pbl_test_assert_ptr_eq(a->list_node.next, &s_objects[1]);
  pbl_test_assert_ptr_eq(a->list_node.prev, &s_objects[3]);
  pbl_test_assert_ptr_eq(a->implementation, &s_implementation);
  pbl_test_assert_ptr_eq(a->handlers.started, prv_started);
  pbl_test_assert_ptr_eq(a->handlers.stopped, prv_stopped);
  pbl_test_assert_ptr_eq(a->context, &s_objects[4]);
  pbl_test_assert_eq(a->abs_start_time_ms, 123456);
  pbl_test_assert_eq(a->delay_ms, 250);
  pbl_test_assert_eq(a->duration_ms, 1000);
  pbl_test_assert_eq(a->curve, 5);
  pbl_test_assert(a->is_completed);
  pbl_test_assert_eq(a->custom_curve_function, 0xABCDE);
}

PBL_TEST(samsa_types, animation_legacy2) {
  const SamsaType *t = &g_samsa_animation_legacy2_type;
  pbl_test_assert_str_eq(t->name, "AnimationLegacy2");
  pbl_test_assert_eq(t->guest_size, 40);
  pbl_test_assert_eq(t->host_size, sizeof(AnimationLegacy2));

  uint8_t g[40];
  memset(g, 0, sizeof(g));
  prv_fill_animation(g);

  AnimationLegacy2 a = {};
  t->g2h(g, &a);
  prv_check_animation(&a);
  pbl_test_assert_ptr_eq(s_obj_in_type, g_samsa_type_AnimationLegacy2Implementation);

  uint8_t back[40];
  memset(back, 0, sizeof(back));
  t->h2g(&a, back);
  pbl_test_assert_mem_eq(back, g, sizeof(g));
}

PBL_TEST(samsa_types, animation_legacy2_shadow) {
  // the app may only change the timing of a firmware animation
  uint8_t g[40];
  memset(g, 0, sizeof(g));
  prv_fill_animation(g);
  AnimationLegacy2 a = {.abs_start_time_ms = 1, .curve = 2};
  g_samsa_animation_legacy2_type.shadow_g2h(g, &a);
  pbl_test_assert_eq(a.delay_ms, 250);
  pbl_test_assert_eq(a.duration_ms, 1000);
  pbl_test_assert_eq(a.abs_start_time_ms, 1);
  pbl_test_assert_eq(a.curve, 2);
  pbl_test_assert(a.implementation == NULL);
}

PBL_TEST(samsa_types, property_animation_legacy2) {
  const SamsaType *t = &g_samsa_property_animation_legacy2_type;
  pbl_test_assert_str_eq(t->name, "PropertyAnimationLegacy2");
  pbl_test_assert_eq(t->guest_size, 60);
  pbl_test_assert_eq(t->host_size, sizeof(PropertyAnimationLegacy2));

  uint8_t g[60];
  memset(g, 0, sizeof(g));
  prv_fill_animation(g);
  prv_wr_grect(g, 40, GRect(10, 20, 30, 40));
  prv_wr_grect(g, 48, GRect(-1, -2, 3, 4));
  prv_wr32(g, 56, GUEST(6));

  PropertyAnimationLegacy2 p = {};
  t->g2h(g, &p);
  prv_check_animation(&p.animation);
  pbl_test_assert_ptr_eq(s_obj_in_type, g_samsa_type_PropertyAnimationLegacy2Implementation);
  pbl_test_assert(grect_equal(&p.values.to.grect, &GRect(10, 20, 30, 40)));
  pbl_test_assert(grect_equal(&p.values.from.grect, &GRect(-1, -2, 3, 4)));
  pbl_test_assert_ptr_eq(p.subject, &s_objects[6]);

  uint8_t back[60];
  memset(back, 0, sizeof(back));
  t->h2g(&p, back);
  pbl_test_assert_mem_eq(back, g, sizeof(g));

  // the app's view of a firmware animation: timing and values only
  PropertyAnimationLegacy2 shadow = {};
  t->shadow_g2h(g, &shadow);
  pbl_test_assert_eq(shadow.animation.duration_ms, 1000);
  pbl_test_assert(shadow.animation.implementation == NULL);
  pbl_test_assert(grect_equal(&shadow.values.to.grect, &GRect(10, 20, 30, 40)));
  pbl_test_assert_ptr_eq(shadow.subject, &s_objects[6]);
}
