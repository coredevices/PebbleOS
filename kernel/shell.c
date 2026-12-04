/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <string.h>

#include <pbl/kernel/delay.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/heap.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mpu.h>
#include <pbl/kernel/reboot.h>
#include <pbl/kernel/sched.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/work.h>
#include <pbl/shell/shell.h>
#include <pbl/util/size.h>

PBL_SHELL_SUBCMD_SET_CREATE(sub_kernel);
PBL_SHELL_CMD_REGISTER(kernel, sub_kernel, "Kernel", nullptr);

static int prv_cmd_reboot(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_reboot();
}

static int prv_cmd_panic(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_panic("You asked for this!");
}

PBL_SHELL_SUBCMD_ADD(sub_kernel, reboot, nullptr, "Reboot the system", prv_cmd_reboot, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_kernel, panic, nullptr, "Trigger a panic", prv_cmd_panic, 0, 0);

#ifdef CONFIG_MALLOC_INSTRUMENTATION
static void prv_heap_dump_line(const char *line, void *arg) {
  pbl_shell_print(arg, "%s", line);
}

static int prv_cmd_heap(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_heap_dump(pbl_malloc_heap(), prv_heap_dump_line, (void *)sh);
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_kernel, heap, nullptr, "Dump the kernel heap", prv_cmd_heap, 0, 0);
#endif

#ifdef CONFIG_KERNEL_SHELL
static int prv_cmd_poweroff(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_power_off();
}

static int prv_cmd_powercut(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret;

  ret = pbl_power_cut();
  pbl_shell_error(sh, "power cut failed (%d)", ret);

  return ret;
}

static int prv_cmd_hang(const struct pbl_shell *sh, size_t argc, char **argv) {
  if (strcmp(argv[1], "thread") == 0) {
    // No other thread runs, the task watchdog's included
    pbl_shell_print(sh, "Spinning with the scheduler locked");
    pbl_sched_lock();
  } else if (strcmp(argv[1], "locked") == 0) {
    pbl_shell_print(sh, "Spinning with the kernel locked");
    pbl_irq_lock();
  } else {
    pbl_shell_error(sh, "invalid mode '%s'", argv[1]);
    return -EINVAL;
  }

  for (;;) {
  }
}

PBL_SHELL_SUBCMD_ADD(sub_kernel, poweroff, nullptr, "Power the system off", prv_cmd_poweroff, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_kernel, powercut, nullptr, "Cut the power of the system", prv_cmd_powercut,
                     0, 0);
PBL_SHELL_SUBCMD_ADD(sub_kernel, hang, nullptr, "Spin until the watchdog resets <thread|locked>",
                     prv_cmd_hang, 2, 0);

#ifdef CONFIG_MPU
static void prv_mpu_line(void *ctx, const char *line) {
  pbl_shell_print(ctx, "%s", line);
}

static int prv_cmd_mpu(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_mpu_regions_print(prv_mpu_line, (void *)sh);
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_kernel, mpu, nullptr, "Dump the MPU regions", prv_cmd_mpu, 0, 0);
#endif

#ifdef CONFIG_KERNEL_SYS_WORKQ_HIGH
static uint16_t s_waste_count;
static uint16_t s_waste_delay;

static void prv_waste_time_cb(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_abusive_timer, prv_waste_time_cb);

static void prv_waste_time_cb(struct pbl_work *work) {
  for (int i = 0; i < s_waste_delay; ++i) {
    pbl_busy_wait_us(1000);
  }
  if (--s_waste_count > 0) {
    pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_abusive_timer, PBL_MSEC(1));
  }
}

static int prv_cmd_waste_time(const struct pbl_shell *sh, size_t argc, char **argv) {
  unsigned long count;
  unsigned long delay;

  if (pbl_shell_strtoul(argv[1], &count) != 0 || count == 0 || count > 0xFFFF) {
    pbl_shell_error(sh, "invalid count '%s'", argv[1]);
    return -EINVAL;
  }

  if (pbl_shell_strtoul(argv[2], &delay) != 0 || delay == 0 || delay > 0xFFFF) {
    pbl_shell_error(sh, "invalid delay '%s'", argv[2]);
    return -EINVAL;
  }

  s_waste_count = count;
  s_waste_delay = delay;
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_abusive_timer, PBL_MSEC(100));

  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_kernel, waste_time, nullptr,
                     "Busy-wait on the high priority work queue <count> <delay_ms>",
                     prv_cmd_waste_time, 3, 0);
#endif

static uint64_t prv_next_tick(void) {
  uint64_t t = pbl_uptime_ticks();
  while (pbl_uptime_ticks() == t) {
  }
  return t + 1;
}

static int prv_cmd_audit_delay(const struct pbl_shell *sh, size_t argc, char **argv) {
  // Cycle counter rate against the tick, over one second.
  uint64_t t0 = prv_next_tick();
  uint32_t c0 = pbl_cycle_get_32();
  while (pbl_uptime_ticks() < t0 + PBL_TICK_HZ) {
  }
  uint32_t measured = pbl_cycle_get_32() - c0;
  uint32_t nominal = pbl_cycles_per_sec();
  int32_t ppm = (int32_t)(((int64_t)measured - nominal) * 1000000 / nominal);
  pbl_shell_print(sh, "cycles/s: nominal %" PRIu32 ", measured %" PRIu32 " (%" PRId32 " ppm)",
                  nominal, measured, ppm);

  // A long busy wait against the tick.
  t0 = prv_next_tick();
  pbl_busy_wait_us(1000000);
  uint32_t elapsed_ms = pbl_ticks_to_ms((pbl_tick_t)(pbl_uptime_ticks() - t0));
  pbl_shell_print(sh, "busy wait 1000000 us: %" PRIu32 " ms", elapsed_ms);

  // Short busy waits against the cycle counter, without interruptions.
  static uint32_t s_took_ns[500];
  pbl_irq_lock();
  pbl_busy_wait_us(1); // warm the cache
  for (uint32_t i = 0; i < PBL_ARRAY_SIZE(s_took_ns); i++) {
    uint32_t start = pbl_cycle_get_32();
    pbl_busy_wait_us(2 * i + 1);
    s_took_ns[i] =
        (uint32_t)(((uint64_t)(pbl_cycle_get_32() - start) * 1000000000U) / pbl_cycles_per_sec());
  }
  pbl_irq_unlock();

  uint32_t short_waits = 0;
  uint32_t max_over_ns = 0;
  for (uint32_t i = 0; i < PBL_ARRAY_SIZE(s_took_ns); i++) {
    uint32_t ns = (2 * i + 1) * 1000U;
    if (s_took_ns[i] < ns) {
      pbl_shell_print(sh, "busy wait %" PRIu32 " us: took %" PRIu32 " ns", ns / 1000U,
                      s_took_ns[i]);
      short_waits++;
    } else if (s_took_ns[i] - ns > max_over_ns) {
      max_over_ns = s_took_ns[i] - ns;
    }
  }
  pbl_shell_print(sh, "busy wait 1..999 us: %" PRIu32 " short, at most %" PRIu32 " ns over",
                  short_waits, max_over_ns);
  return 0;
}

PBL_SHELL_SUBCMD_ADD(sub_kernel, audit_delay, nullptr, "Audit the cycle counter and busy waits",
                     prv_cmd_audit_delay, 0, 0);
#endif
