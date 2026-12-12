/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/logging/logging.h>
#include <pbl/profiler/profiler.h>

#include <pbl_test.h>
#include <profiler/profiler_priv.h>

PBL_PROFILER_NODE_DEFINE(alpha);
PBL_PROFILER_NODE_DEFINE(beta);
PBL_PROFILER_NODE_DEFINE(gamma);
PBL_PROFILER_NODE_DEFINE(a_rather_long_profiler_node_name);

static uint32_t s_cycles;
static uint32_t s_hz;
static bool s_from_user;
static char s_lines[8][128];
static int s_num_lines;

uint32_t arch_cycle_get_32(void) {
  return s_cycles;
}

uint32_t pbl_cycles_per_sec(void) {
  return s_hz;
}

bool arch_syscall_returns_to_user(void *ret_addr) {
  return s_from_user;
}

void pbl_log(uint8_t log_level, const char *src_filename, int src_line_number, const char *fmt,
             ...) {
  va_list args;

  pbl_test_assert_eq(log_level, LOG_LEVEL_INFO);
  pbl_test_assert(s_num_lines < 8);
  va_start(args, fmt);
  vsnprintf(s_lines[s_num_lines++], sizeof(s_lines[0]), fmt, args);
  va_end(args);
}

static void prv_emit(const char *line, void *ctx) {
  pbl_test_assert_ptr_eq(ctx, s_lines);
  pbl_test_assert(s_num_lines < 8);
  snprintf(s_lines[s_num_lines++], sizeof(s_lines[0]), "%s", line);
}

// Runs a node for @p cycles.
static void prv_run(struct pbl_profiler_node *node, uint32_t cycles) {
  pbl_profiler_node_start(node);
  s_cycles += cycles;
  pbl_profiler_node_stop(node);
}

PBL_TEST_SETUP(profiler) {
  s_cycles = 1000;
  s_hz = 1000000;
  s_from_user = false;
  memset(s_lines, 0, sizeof(s_lines));
  s_num_lines = 0;
  pbl_profiler_reset();
}

PBL_TEST(profiler, duration) {
  pbl_test_assert_eq(pbl_profiler_duration_cycles(), 0);

  pbl_profiler_start();
  s_cycles += 250;
  pbl_profiler_stop();
  pbl_test_assert_eq(pbl_profiler_duration_cycles(), 250);

  // The cycle counter wraps around.
  s_cycles = UINT32_MAX - 9;
  pbl_profiler_start();
  s_cycles += 20;
  pbl_profiler_stop();
  pbl_test_assert_eq(pbl_profiler_duration_cycles(), 20);

  pbl_profiler_reset();
  pbl_test_assert_eq(pbl_profiler_duration_cycles(), 0);
}

PBL_TEST(profiler, cycles_to_us) {
  s_hz = 64000000;
  pbl_test_assert_eq(pbl_profiler_cycles_to_us(64), 1);
  pbl_test_assert_eq(pbl_profiler_cycles_to_us(63), 0);
  pbl_test_assert_eq(pbl_profiler_cycles_to_us(64000000), 1000000);
  // No overflow in between.
  pbl_test_assert_eq(pbl_profiler_cycles_to_us(UINT32_MAX), 67108863);
}

PBL_TEST(profiler, nodes) {
  prv_run(&pbl_profiler_node_alpha, 10);
  prv_run(&pbl_profiler_node_alpha, 15);
  prv_run(&pbl_profiler_node_beta, 7);

  pbl_test_assert_eq(PBL_PROFILER_NODE_COUNT(alpha), 2);
  pbl_test_assert_eq(PBL_PROFILER_NODE_TOTAL_CYCLES(alpha), 25);
  pbl_test_assert_eq(PBL_PROFILER_NODE_COUNT(beta), 1);
  pbl_test_assert_eq(PBL_PROFILER_NODE_TOTAL_CYCLES(beta), 7);
  pbl_test_assert_eq(PBL_PROFILER_NODE_COUNT(gamma), 0);

  s_hz = 5;
  pbl_test_assert_eq(PBL_PROFILER_NODE_TOTAL_US(alpha), 5000000);

  pbl_profiler_reset();
  pbl_test_assert_eq(PBL_PROFILER_NODE_COUNT(alpha), 0);
  pbl_test_assert_eq(PBL_PROFILER_NODE_TOTAL_CYCLES(alpha), 0);
  pbl_test_assert_eq(pbl_profiler_node_alpha.start, 0);
}

PBL_TEST(profiler, macros) {
  PBL_PROFILER_NODE_START(gamma);
  s_cycles += 3;
  PBL_PROFILER_NODE_STOP(gamma);
  pbl_test_assert_eq(PBL_PROFILER_NODE_COUNT(gamma), 1);
  pbl_test_assert_eq(PBL_PROFILER_NODE_TOTAL_CYCLES(gamma), 3);
}

// Calls from apps only reach the nodes the firmware defines.
PBL_TEST(profiler, from_user) {
  struct pbl_profiler_node forged = {.name = "forged"};

  s_from_user = true;
  prv_run(&pbl_profiler_node_beta, 9);
  pbl_test_assert_eq(PBL_PROFILER_NODE_COUNT(beta), 1);
  pbl_test_assert_eq(PBL_PROFILER_NODE_TOTAL_CYCLES(beta), 9);

  forged.start = 5;
  prv_run(&forged, 9);
  pbl_test_assert_eq(forged.start, 5);
  pbl_test_assert_eq(forged.count, 0);
  pbl_test_assert_eq(forged.total, 0);

  s_from_user = false;
  prv_run(&forged, 9);
  pbl_test_assert_eq(forged.count, 1);
  pbl_test_assert_eq(forged.total, 9);
}

PBL_TEST(profiler, stats) {
  s_hz = 2000000;
  pbl_profiler_start();
  prv_run(&pbl_profiler_node_alpha, 200);
  prv_run(&pbl_profiler_node_alpha, 200);
  prv_run(&pbl_profiler_node_gamma, 1000);
  prv_run(&pbl_profiler_node_a_rather_long_profiler_node_name, 400);
  s_cycles += 200;

  pbl_profiler__stats(prv_emit, s_lines);

  pbl_test_assert_eq(s_num_lines, 5);
  pbl_test_assert_str_eq(s_lines[0], "Ran for 2000 cycles (1000 us) at 2000000 Hz");
  pbl_test_assert_str_eq(
      s_lines[1], "Name                     Count    Cycles      Time (us)       Avg (us) % CPU  ");
  pbl_test_assert_str_eq(
      s_lines[2], "gamma                    1        1000        500             500      50     ");
  // Equal totals come in link order; nodes that never ran are left out.
  if (&pbl_profiler_node_ref_alpha < &pbl_profiler_node_ref_a_rather_long_profiler_node_name) {
    pbl_test_assert_str_eq(
        s_lines[3],
        "alpha                    2        400         200             100      20     ");
    pbl_test_assert_str_eq(
        s_lines[4],
        "a_rather_long_profiler_n 1        400         200             200      20     ");
  } else {
    pbl_test_assert_str_eq(
        s_lines[3],
        "a_rather_long_profiler_n 1        400         200             200      20     ");
    pbl_test_assert_str_eq(
        s_lines[4],
        "alpha                    2        400         200             100      20     ");
  }
}

PBL_TEST(profiler, stats_without_a_run) {
  prv_run(&pbl_profiler_node_beta, 10);
  s_cycles = 0;
  pbl_profiler__stats(prv_emit, s_lines);

  // Never started: the duration is 0, and so are the shares.
  pbl_test_assert_eq(s_num_lines, 3);
  pbl_test_assert_str_eq(s_lines[0], "Ran for 0 cycles (0 us) at 1000000 Hz");
  pbl_test_assert_str_eq(
      s_lines[2], "beta                     1        10          10              10       0      ");
}

PBL_TEST(profiler, print_stats) {
  prv_run(&pbl_profiler_node_beta, 10);
  pbl_profiler_print_stats();

  pbl_test_assert_eq(s_num_lines, 3);
  pbl_test_assert_str_eq(s_lines[0], "Ran for 1010 cycles (1010 us) at 1000000 Hz");
  pbl_test_assert(strncmp(s_lines[2], "beta ", 5) == 0);
}
