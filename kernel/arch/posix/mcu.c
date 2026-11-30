/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/irq.h>
#include <pbl/mcu/fpu.h>

#include <arch.h>

// The host has no interrupt controller or caches to maintain: interrupts come
// from host threads (see native.c).

void pbl_irq_init(void) {
}

void pbl_irq_enable(pbl_irq_t irq) {
}

void pbl_irq_disable(pbl_irq_t irq) {
}

bool pbl_irq_is_enabled(pbl_irq_t irq) {
  return true;
}

void pbl_irq_set_pending(pbl_irq_t irq) {
}

void pbl_irq_clear_pending(pbl_irq_t irq) {
}

void mcu_fpu_cleanup(void) {
}
