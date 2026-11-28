/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl_arch_csr.h>
#include <riscv_cpu.h>

void riscv_cpu_init(void) {
  // The VEVIF CSRs, which switch threads, and VTIM, which counts cycles, are real-time peripherals
  arch_csr_write(NORDIC_VPR_CSR_CTRL,
                 (arch_csr_read(NORDIC_VPR_CSR_CTRL) & ~NORDIC_VPR_CTRL_KEY_MSK) |
                     NORDIC_VPR_CTRL_KEY | NORDIC_VPR_CTRL_ENABLERTPERIPH);

  // One 32-bit counter, wrapping, which only counts once written
  arch_csr_write(NORDIC_VPR_CSR_CNTMODE0, NORDIC_VPR_CNTMODE_WRAP);
  arch_csr_write(NORDIC_VPR_CSR_CNTMODE1, NORDIC_VPR_CNTMODE_COMBINE);
  arch_csr_write(NORDIC_VPR_CSR_CNT, UINT32_MAX);
}
