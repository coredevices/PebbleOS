/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "kernel.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <string.h>

#include <pbl/kernel/idle.h>
#ifdef CONFIG_KERNEL_SHELL
#include <pbl/kernel/time.h>
#include <pbl/shell/shell.h>
#endif
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/size.h>

PBL_ITERABLE_SECTION_DECLARE(const struct pbl_idle_hook, idle_hooks);
PBL_ITERABLE_SECTION_DECLARE(const struct pbl_idle_hook, idle_late);

// One bit per hook.
typedef uint32_t idle_hook_mask_t;
#define IDLE_HOOKS_MAX (sizeof(idle_hook_mask_t) * CHAR_BIT)

#ifndef CONFIG_SOC_HAS_IDLE_STATES
const struct pbl_idle_state pbl_soc_idle_states[] = {
  {.name = "wfi", .min_ticks = 1, .exit_ticks = 0, .enter = pbl_cpu_idle},
};
const size_t pbl_soc_num_idle_states = PBL_ARRAY_SIZE(pbl_soc_idle_states);
#endif

static uint64_t s_residency_us[PBL_IDLE_STATES_MAX];
static uint8_t s_blocks[PBL_IDLE_STATES_MAX];
static struct pbl_idle_latency_request *s_requests;
// Longest time to wake up every request tolerates.
static pbl_tick_t s_latency_ticks = PBL_TICK_FOREVER;
static bool s_disabled;

#ifdef CONFIG_RAMFUNC
extern uint8_t __ramfunc_start[];
extern uint8_t __ramfunc_end[];

static bool prv_runs_from_ram(void *fn) {
  return fn == nullptr || ((uint8_t *)fn >= __ramfunc_start && (uint8_t *)fn < __ramfunc_end);
}
#endif

void idle_init(void) {
  PBL_ASSERTN((size_t)(PBL_ITERABLE_SECTION_END(idle_hooks) -
                       PBL_ITERABLE_SECTION_START(idle_hooks)) <= IDLE_HOOKS_MAX);

#ifdef CONFIG_RAMFUNC
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_idle_hook, idle_late, hook) {
    PBL_ASSERTN(prv_runs_from_ram(hook->enter) && prv_runs_from_ram(hook->exit));
  }
#endif
}

// The hooks worth calling for @p ticks that wake up in time, one bit each; adds the time they
// take to wake up.
static idle_hook_mask_t prv_hooks_select(pbl_tick_t ticks, pbl_tick_t *exit_ticks) {
  idle_hook_mask_t hooks = 0U;
  size_t n = 0U;

  for (const struct pbl_idle_hook *hook = PBL_ITERABLE_SECTION_START(idle_hooks);
       hook < PBL_ITERABLE_SECTION_END(idle_hooks); hook++, n++) {
    const struct pbl_idle_hook_times *times = hook->times;

    if (times->min_ticks != 0U && ticks >= times->min_ticks &&
        *exit_ticks + times->exit_ticks <= s_latency_ticks) {
      hooks |= PBL_BIT(n);
      *exit_ticks += times->exit_ticks;
    }
  }

  return hooks;
}

static void prv_hooks_enter(idle_hook_mask_t hooks, pbl_idle_state_id_t state) {
  size_t n = 0U;

  for (const struct pbl_idle_hook *hook = PBL_ITERABLE_SECTION_START(idle_hooks);
       hook < PBL_ITERABLE_SECTION_END(idle_hooks); hook++, n++) {
    if ((hooks & PBL_BIT(n)) != 0U && hook->enter != nullptr) {
      hook->enter(state, hook->arg);
    }
  }
}

static void prv_hooks_exit(idle_hook_mask_t hooks, pbl_idle_state_id_t state) {
  size_t n =
      (size_t)(PBL_ITERABLE_SECTION_END(idle_hooks) - PBL_ITERABLE_SECTION_START(idle_hooks));

  for (const struct pbl_idle_hook *hook = PBL_ITERABLE_SECTION_END(idle_hooks);
       hook > PBL_ITERABLE_SECTION_START(idle_hooks);) {
    hook--;
    n--;
    if ((hooks & PBL_BIT(n)) != 0U && hook->exit != nullptr) {
      hook->exit(state, hook->arg);
    }
  }
}

void idle_enter(pbl_tick_t ticks) {
  const struct pbl_idle_state *state;
  pbl_tick_t exit_ticks;
  idle_hook_mask_t hooks;
  uint64_t start_us;
  int i;

  if (s_disabled || ticks == 0U) {
    return;
  }

  PBL_ASSERTN(pbl_soc_num_idle_states <= PBL_IDLE_STATES_MAX);

  // The deepest state short of the shallowest blocked one that is worth entering and wakes up
  // in time.
  for (i = 0; i < (int)pbl_soc_num_idle_states && s_blocks[i] == 0U; i++) {
  }
  for (i--; i >= 0; i--) {
    if (ticks >= pbl_soc_idle_states[i].min_ticks &&
        pbl_soc_idle_states[i].exit_ticks <= s_latency_ticks) {
      break;
    }
  }
  if (i < 0) {
    return;
  }
  state = &pbl_soc_idle_states[i];

  exit_ticks = state->exit_ticks;
  hooks = prv_hooks_select(ticks, &exit_ticks);

  start_us = timekeeping_idle_begin(ticks, exit_ticks);
  prv_hooks_enter(hooks, (pbl_idle_state_id_t)i);
  // The interrupt lock would keep the kernel's interrupts from waking the CPU up.
  state->enter();
  prv_hooks_exit(hooks, (pbl_idle_state_id_t)i);
  s_residency_us[i] += timekeeping_idle_end() - start_us;
}

PBL_SECTION_RAM void pbl_idle_hooks_late_enter(pbl_idle_state_id_t state) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_idle_hook, idle_late, hook) {
    if (hook->enter != nullptr) {
      hook->enter(state, hook->arg);
    }
  }
}

PBL_SECTION_RAM void pbl_idle_hooks_late_exit(pbl_idle_state_id_t state) {
  for (const struct pbl_idle_hook *hook = PBL_ITERABLE_SECTION_END(idle_late);
       hook > PBL_ITERABLE_SECTION_START(idle_late);) {
    hook--;
    if (hook->exit != nullptr) {
      hook->exit(state, hook->arg);
    }
  }
}

void pbl_idle_hook_set_times(const struct pbl_idle_hook *hook, uint32_t min_us, uint32_t exit_us) {
  pbl_tick_t min_ticks = PBL_US_TO_TICKS_CEIL(min_us);

  unsigned int key = arch_irq_lock();
  hook->times->min_ticks = min_ticks != 0U ? min_ticks : 1U;
  hook->times->exit_ticks = PBL_US_TO_TICKS_CEIL(exit_us);
  arch_irq_unlock(key);
}

void pbl_idle_state_block(pbl_idle_state_id_t state) {
  PBL_ASSERTN(state < PBL_IDLE_STATES_MAX);

  unsigned int key = arch_irq_lock();
  PBL_ASSERTN(s_blocks[state] < UINT8_MAX);
  s_blocks[state]++;
  arch_irq_unlock(key);
}

void pbl_idle_state_release(pbl_idle_state_id_t state) {
  PBL_ASSERTN(state < PBL_IDLE_STATES_MAX);

  unsigned int key = arch_irq_lock();
  PBL_ASSERTN(s_blocks[state] > 0U);
  s_blocks[state]--;
  arch_irq_unlock(key);
}

static void prv_latency_update(void) {
  s_latency_ticks = PBL_TICK_FOREVER;
  for (const struct pbl_idle_latency_request *req = s_requests; req != nullptr; req = req->next) {
    s_latency_ticks = PBL_MIN(s_latency_ticks, req->ticks);
  }
}

void pbl_idle_latency_request_add(struct pbl_idle_latency_request *req, uint32_t us) {
  req->ticks = (pbl_tick_t)(((uint64_t)us * PBL_TICK_HZ) / 1000000U);

  unsigned int key = arch_irq_lock();
  req->next = s_requests;
  s_requests = req;
  prv_latency_update();
  arch_irq_unlock(key);
}

void pbl_idle_latency_request_remove(struct pbl_idle_latency_request *req) {
  unsigned int key = arch_irq_lock();
  for (struct pbl_idle_latency_request **it = &s_requests; *it != nullptr; it = &(*it)->next) {
    if (*it == req) {
      *it = req->next;
      break;
    }
  }
  prv_latency_update();
  arch_irq_unlock(key);
}

void pbl_idle_set_enabled(bool enable) {
  s_disabled = !enable;
}

uint64_t pbl_idle_residency_us(pbl_idle_state_id_t state) {
  uint64_t us;

  if (state >= PBL_IDLE_STATES_MAX) {
    return 0U;
  }

  unsigned int key = arch_irq_lock();
  us = s_residency_us[state];
  arch_irq_unlock(key);

  return us;
}

#ifdef CONFIG_KERNEL_SHELL
static bool s_shell_blocks[PBL_IDLE_STATES_MAX];

static int prv_state_find(const struct pbl_shell *sh, const char *name) {
  for (size_t i = 0; i < pbl_soc_num_idle_states; i++) {
    if (strcmp(pbl_soc_idle_states[i].name, name) == 0) {
      return (int)i;
    }
  }

  pbl_shell_error(sh, "unknown idle state '%s'", name);
  return -EINVAL;
}

static int prv_cmd_states(const struct pbl_shell *sh, size_t argc, char **argv) {
  for (size_t i = 0; i < pbl_soc_num_idle_states; i++) {
    pbl_shell_print(sh, "%-10s blocks %3u", pbl_soc_idle_states[i].name, (unsigned int)s_blocks[i]);
  }
  pbl_shell_print(sh, "idle %s", s_disabled ? "off" : "on");
  return 0;
}

static uint32_t prv_pct(uint64_t part_us, uint64_t total_us) {
  return (total_us > 0U) ? (uint32_t)PBL_MIN((part_us * 100U) / total_us, 100U) : 0U;
}

static int prv_cmd_stats(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint64_t total_us = (pbl_uptime_ticks() * 1000000U) / PBL_TICK_HZ;
  uint64_t idle_us = 0U;

  for (size_t i = 0; i < pbl_soc_num_idle_states; i++) {
    idle_us += pbl_idle_residency_us(i);
  }

  uint64_t run_us = (total_us > idle_us) ? (total_us - idle_us) : 0U;
  pbl_shell_print(sh, "%-10s %10" PRIu32 " ms (%" PRIu32 " %%)", "run", (uint32_t)(run_us / 1000U),
                  prv_pct(run_us, total_us));
  for (size_t i = 0; i < pbl_soc_num_idle_states; i++) {
    uint64_t us = pbl_idle_residency_us(i);
    pbl_shell_print(sh, "%-10s %10" PRIu32 " ms (%" PRIu32 " %%)", pbl_soc_idle_states[i].name,
                    (uint32_t)(us / 1000U), prv_pct(us, total_us));
  }
  pbl_shell_print(sh, "%-10s %10" PRIu32 " ms", "total", (uint32_t)(total_us / 1000U));
  return 0;
}

static int prv_cmd_block(const struct pbl_shell *sh, size_t argc, char **argv) {
  int state = prv_state_find(sh, argv[1]);

  if (state < 0) {
    return state;
  }

  if (!s_shell_blocks[state]) {
    pbl_idle_state_block(state);
    s_shell_blocks[state] = true;
  }
  return 0;
}

static int prv_cmd_release(const struct pbl_shell *sh, size_t argc, char **argv) {
  int state = prv_state_find(sh, argv[1]);

  if (state < 0) {
    return state;
  }

  if (s_shell_blocks[state]) {
    pbl_idle_state_release(state);
    s_shell_blocks[state] = false;
  }
  return 0;
}

static int prv_cmd_on(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_idle_set_enabled(true);
  return 0;
}

static int prv_cmd_off(const struct pbl_shell *sh, size_t argc, char **argv) {
  pbl_idle_set_enabled(false);
  return 0;
}

static const struct pbl_shell_cmd sub_idle[] = {
  PBL_SHELL_CMD_ARG(block, nullptr, "Keep the CPU out of a state and deeper ones <state>",
                    prv_cmd_block, 2, 0),
  PBL_SHELL_CMD_ARG(off, nullptr, "Keep the CPU out of idle", prv_cmd_off, 1, 0),
  PBL_SHELL_CMD_ARG(on, nullptr, "Let the CPU idle again", prv_cmd_on, 1, 0),
  PBL_SHELL_CMD_ARG(release, nullptr, "Release a block taken with block <state>", prv_cmd_release,
                    2, 0),
  PBL_SHELL_CMD_ARG(states, nullptr, "Show the idle states and their blocks", prv_cmd_states, 1, 0),
  PBL_SHELL_CMD_ARG(stats, nullptr, "Show the CPU time per idle state since boot", prv_cmd_stats, 1,
                    0),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_SUBCMD_ADD(sub_kernel, idle, sub_idle, "CPU idle states", nullptr, 0, 0);
#endif
