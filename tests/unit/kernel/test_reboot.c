/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/kernel/irq.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/sched.h>

#include <pbl_test.h>
#include <sys/wait.h>
#include <unistd.h>

// Prepare handlers run on the first request only, so each test makes its requests in a child
// process, which reports what ran.

#ifdef CONFIG_SOC_HAS_RESET
#define RESET "soc_reset"
#else
#define RESET "reset"
#endif

#ifdef CONFIG_SOC_HAS_POWER_OFF
#define POWER_OFF "soc_power_off"
#else
#define POWER_OFF RESET
#endif

static char s_log[512];
static jmp_buf *s_reset_jmp;
static int s_pipe;
static bool s_in_isr;
static bool s_irq_locked;
static bool s_kernel_running;
static int s_cut_a_ret;
static int s_cut_b_ret;
static bool s_reenter;

static void prv_log(const char *str) {
  size_t len = strlen(s_log);

  snprintf(&s_log[len], sizeof(s_log) - len, "%s%s", (len > 0) ? " " : "", str);
}

[[noreturn]] static void prv_exit(int status) {
  size_t len = strlen(s_log);

  if (write(s_pipe, s_log, len) != (ssize_t)len) {
    status = 2;
  }
  exit(status);
}

[[noreturn]] static void prv_reset(const char *how) {
  prv_log(how);
  if (s_reset_jmp == nullptr) {
    prv_log("unexpected");
    prv_exit(1);
  }
  longjmp(*s_reset_jmp, 1);
}

#ifdef CONFIG_SOC_HAS_RESET
[[noreturn]] void pbl_soc_reset(void) {
  prv_reset("soc_reset");
}
#else
[[noreturn]] void arch_reset(void) {
  prv_reset("reset");
}
#endif

#ifdef CONFIG_SOC_HAS_POWER_OFF
[[noreturn]] void pbl_soc_power_off(void) {
  prv_reset("soc_power_off");
}
#endif

void pbl_irq_lock(void) {
  prv_log("irq");
}

bool pbl_in_isr(void) {
  return s_in_isr;
}

bool pbl_irq_is_locked(void) {
  return s_irq_locked;
}

bool pbl_kernel_is_running(void) {
  return s_kernel_running;
}

// Makes a request, which ends in a reset or returns.
#define REQUEST(call)        \
  do {                       \
    jmp_buf _jmp;            \
    s_reset_jmp = &_jmp;     \
    if (setjmp(_jmp) == 0) { \
      call;                  \
      prv_log("returned");   \
    }                        \
    s_reset_jmp = nullptr;   \
    prv_log("|");            \
  } while (0)

static void prv_handler(enum pbl_sys_off_mode mode, void *user_data) {
  prv_log(user_data);
}

static void prv_reentering_handler(enum pbl_sys_off_mode mode, void *user_data) {
  prv_log(user_data);
  if (s_reenter) {
    pbl_reboot();
  }
}

static int prv_check_a(void *user_data) {
  return s_cut_a_ret;
}

static int prv_check_b(void *user_data) {
  return s_cut_b_ret;
}

PBL_SYS_OFF_HANDLER_DEFINE(rp_a, PBL_SYS_OFF_RESTART_PREPARE, PBL_SYS_OFF_PRIO_DEFAULT, prv_handler,
                           "rp_a");
PBL_SYS_OFF_HANDLER_DEFINE(rp_lo, PBL_SYS_OFF_RESTART_PREPARE, PBL_SYS_OFF_PRIO_LOW, prv_handler,
                           "rp_lo");
PBL_SYS_OFF_HANDLER_DEFINE(rp_b, PBL_SYS_OFF_RESTART_PREPARE, PBL_SYS_OFF_PRIO_DEFAULT, prv_handler,
                           "rp_b");
PBL_SYS_OFF_HANDLER_DEFINE(rp_hi, PBL_SYS_OFF_RESTART_PREPARE, PBL_SYS_OFF_PRIO_HIGH, prv_handler,
                           "rp_hi");
PBL_SYS_OFF_HANDLER_DEFINE(r_lo, PBL_SYS_OFF_RESTART, PBL_SYS_OFF_PRIO_LOW, prv_handler, "r_lo");
PBL_SYS_OFF_HANDLER_DEFINE(r_hi, PBL_SYS_OFF_RESTART, PBL_SYS_OFF_PRIO_HIGH, prv_handler, "r_hi");
PBL_SYS_OFF_HANDLER_DEFINE(pp, PBL_SYS_OFF_POWER_OFF_PREPARE, PBL_SYS_OFF_PRIO_DEFAULT,
                           prv_reentering_handler, "pp");
PBL_SYS_OFF_HANDLER_DEFINE(po, PBL_SYS_OFF_POWER_OFF, PBL_SYS_OFF_PRIO_DEFAULT, prv_handler, "po");
PBL_SYS_OFF_POWER_CUT_HANDLER_DEFINE(cut_a, PBL_SYS_OFF_PRIO_LOW, prv_check_a, prv_handler,
                                     "cut_a");
PBL_SYS_OFF_POWER_CUT_HANDLER_DEFINE(cut_b, PBL_SYS_OFF_PRIO_HIGH, prv_check_b, prv_handler,
                                     "cut_b");

// Runs @p fn in a child process and returns what it logged.
static const char *prv_run(void (*fn)(void)) {
  static char out[sizeof(s_log)];
  int fds[2];
  int status;
  size_t len = 0;
  ssize_t n;
  pid_t pid;

  pbl_test_assert_eq(pipe(fds), 0);
  fflush(stdout);
  fflush(stderr);
  pid = fork();
  pbl_test_assert(pid >= 0);
  if (pid == 0) {
    close(fds[0]);
    s_pipe = fds[1];
    fn();
    prv_exit(0);
  }

  close(fds[1]);
  while ((n = read(fds[0], &out[len], sizeof(out) - 1 - len)) > 0) {
    len += n;
  }
  out[len] = '\0';
  close(fds[0]);
  pbl_test_assert_eq(waitpid(pid, &status, 0), pid);
  pbl_test_assert_msg(WIFEXITED(status) && WEXITSTATUS(status) == 0, "child failed: %s", out);

  return out;
}

PBL_TEST_SETUP(reboot) {
  s_log[0] = '\0';
  s_reset_jmp = nullptr;
  s_in_isr = false;
  s_irq_locked = false;
  s_kernel_running = true;
  s_cut_a_ret = -ENOTSUP;
  s_cut_b_ret = -ENOTSUP;
  s_reenter = false;
}

static void prv_reboot_twice(void) {
  REQUEST(pbl_reboot());
  REQUEST(pbl_reboot());
}

PBL_TEST(reboot, reboot) {
  // Handlers of the same priority run in link order.
  const char *expected =
      (&pbl_sys_off_handler_rp_a < &pbl_sys_off_handler_rp_b)
          ? "rp_hi rp_a rp_b rp_lo r_hi r_lo irq " RESET " | r_hi r_lo irq " RESET " |"
          : "rp_hi rp_b rp_a rp_lo r_hi r_lo irq " RESET " | r_hi r_lo irq " RESET " |";

  pbl_test_assert_str_eq(prv_run(prv_reboot_twice), expected);
}

static void prv_reboot_from_isr(void) {
  s_in_isr = true;
  REQUEST(pbl_reboot());
  s_in_isr = false;
  REQUEST(pbl_reboot());
}

PBL_TEST(reboot, prepare_skipped_from_isr) {
  pbl_test_assert_str_eq(prv_run(prv_reboot_from_isr),
                         "r_hi r_lo irq " RESET " | r_hi r_lo irq " RESET " |");
}

static void prv_reboot_irq_locked(void) {
  s_irq_locked = true;
  REQUEST(pbl_reboot());
}

PBL_TEST(reboot, prepare_skipped_with_irq_locked) {
  pbl_test_assert_str_eq(prv_run(prv_reboot_irq_locked), "r_hi r_lo irq " RESET " |");
}

static void prv_reboot_before_kernel(void) {
  s_kernel_running = false;
  REQUEST(pbl_reboot());
}

PBL_TEST(reboot, prepare_skipped_before_kernel) {
  pbl_test_assert_str_eq(prv_run(prv_reboot_before_kernel), "r_hi r_lo irq " RESET " |");
}

static void prv_power_off(void) {
  REQUEST(pbl_power_off());
  REQUEST(pbl_power_off());
}

PBL_TEST(reboot, power_off) {
  pbl_test_assert_str_eq(prv_run(prv_power_off),
                         "pp po irq " POWER_OFF " | po irq " POWER_OFF " |");
}

static void prv_reboot_from_handler(void) {
  s_reenter = true;
  REQUEST(pbl_power_off());
}

PBL_TEST(reboot, reboot_from_prepare_handler) {
  pbl_test_assert_str_eq(prv_run(prv_reboot_from_handler), "pp r_hi r_lo irq " RESET " |");
}

static void prv_power_cut_unsupported(void) {
  REQUEST(prv_log(pbl_power_cut() == -ENOTSUP ? "enotsup" : "bad"));
}

PBL_TEST(reboot, power_cut_unsupported) {
  pbl_test_assert_str_eq(prv_run(prv_power_cut_unsupported), "enotsup returned |");
}

static void prv_power_cut_busy(void) {
  s_cut_a_ret = 0;
  s_cut_b_ret = -EBUSY;
  REQUEST(prv_log(pbl_power_cut() == -EBUSY ? "ebusy" : "bad"));
}

PBL_TEST(reboot, power_cut_busy) {
  pbl_test_assert_str_eq(prv_run(prv_power_cut_busy), "ebusy returned |");
}

static void prv_power_cut(void) {
  s_cut_a_ret = 0;
  REQUEST(pbl_power_cut());
}

// Handlers that cannot cut the power are skipped by the check, but all of them run.
PBL_TEST(reboot, power_cut) {
  pbl_test_assert_str_eq(prv_run(prv_power_cut), "pp cut_b cut_a irq " RESET " |");
}

static void prv_emergency(void) {
  REQUEST(pbl_reboot_emergency());
}

PBL_TEST(reboot, emergency) {
  pbl_test_assert_str_eq(prv_run(prv_emergency), "irq " RESET " |");
}
