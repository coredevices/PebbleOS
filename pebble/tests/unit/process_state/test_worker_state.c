/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/util/memory_segment.h>
#include <pbl/util/size.h>

#include <fff.h>
#include <pbl_test.h>
#include <pebble/process_state/worker_state/worker_state.h>
#include <tinymt32.h>

DEFINE_FFF_GLOBALS;

FAKE_VOID_FUNC(accel_service_state_init, AccelServiceState *);
FAKE_VOID_FUNC(plugin_service_state_init, PluginServiceState *);
FAKE_VOID_FUNC(battery_state_service_state_init, BatteryStateServiceState *);
FAKE_VOID_FUNC(backlight_service_state_init, BacklightServiceState *);
FAKE_VOID_FUNC(connection_service_state_init, ConnectionServiceState *);
FAKE_VOID_FUNC(ble_central_state_init, BLECentralState *);
FAKE_VOID_FUNC(tick_timer_service_state_init, TickTimerServiceState *);
FAKE_VOID_FUNC(health_service_state_init, HealthServiceState *);
FAKE_VOID_FUNC(health_service_state_deinit, HealthServiceState *);

#define FAKES(FAKE)                      \
  FAKE(accel_service_state_init)         \
  FAKE(plugin_service_state_init)        \
  FAKE(battery_state_service_state_init) \
  FAKE(backlight_service_state_init)     \
  FAKE(connection_service_state_init)    \
  FAKE(ble_central_state_init)           \
  FAKE(tick_timer_service_state_init)    \
  FAKE(health_service_state_init)        \
  FAKE(health_service_state_deinit)

static uint8_t s_ram[CONFIG_WORKER_RAM_RUNTIME_SIZE * 2] PBL_ALIGNED(8);

static bool prv_in_ram(const void *ptr) {
  return (const uint8_t *)ptr >= s_ram && (const uint8_t *)ptr < s_ram + sizeof(s_ram);
}

static void prv_configure(void) {
  struct pbl_memory_segment ram = {.start = s_ram, .end = s_ram + sizeof(s_ram)};
  pbl_test_assert(worker_state_configure(&ram));
}

PBL_TEST_SETUP(worker_state) {
  FAKES(RESET_FAKE);
  FFF_RESET_HISTORY();
  memset(s_ram, 0xa5, sizeof(s_ram));
}

PBL_TEST(worker_state, configure_too_small) {
  struct pbl_memory_segment ram = {.start = s_ram, .end = s_ram + 16};
  pbl_test_assert(!worker_state_configure(&ram));
}

PBL_TEST(worker_state, init_and_deinit) {
  prv_configure();
  worker_state_init();

  // The random seed is left to be seeded on first use.
  pbl_test_assert_eq(((tinymt32_t *)worker_state_get_rand_ptr())->mat1, 0);
  pbl_test_assert_ptr_eq(accel_service_state_init_fake.arg0_val, worker_state_get_accel_state());
  pbl_test_assert_ptr_eq(plugin_service_state_init_fake.arg0_val,
                         worker_state_get_plugin_service());
  pbl_test_assert_ptr_eq(battery_state_service_state_init_fake.arg0_val,
                         worker_state_get_battery_state_service_state());
  pbl_test_assert_ptr_eq(backlight_service_state_init_fake.arg0_val,
                         worker_state_get_backlight_service_state());
  pbl_test_assert_ptr_eq(connection_service_state_init_fake.arg0_val,
                         worker_state_get_connection_service_state());
  pbl_test_assert_ptr_eq(ble_central_state_init_fake.arg0_val,
                         worker_state_get_ble_central_state());
  pbl_test_assert_ptr_eq(tick_timer_service_state_init_fake.arg0_val,
                         worker_state_get_tick_timer_service_state());
  pbl_test_assert_ptr_eq(health_service_state_init_fake.arg0_val,
                         worker_state_get_health_service_state());

  worker_state_deinit();
  pbl_test_assert_ptr_eq(health_service_state_deinit_fake.arg0_val,
                         worker_state_get_health_service_state());
}

PBL_TEST(worker_state, getters_point_into_the_state) {
  prv_configure();
  void *const ptrs[] = {
    worker_state_get_heap(),
    worker_state_get_gmtime_tm(),
    worker_state_get_localtime_tm(),
    worker_state_get_localtime_zone(),
    worker_state_get_rand_ptr(),
    worker_state_get_accel_state(),
    worker_state_get_compass_config(),
    worker_state_get_plugin_service(),
    worker_state_get_log_state(),
    worker_state_get_battery_state_service_state(),
    worker_state_get_backlight_service_state(),
    worker_state_get_tick_timer_service_state(),
    worker_state_get_connection_service_state(),
    worker_state_get_health_service_state(),
  };
  for (size_t i = 0; i < PBL_ARRAY_SIZE(ptrs); i++) {
    pbl_test_assert_msg(prv_in_ram(ptrs[i]), "getter %zu", i);
    for (size_t j = 0; j < i; j++) {
      pbl_test_assert_msg(ptrs[i] != ptrs[j], "getters %zu and %zu", j, i);
    }
  }
}
