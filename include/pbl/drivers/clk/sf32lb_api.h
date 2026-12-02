/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

/**
 * @defgroup drivers_clk_sf32lb_api SF32LB RCC calls
 * @ingroup drivers_clk_sf32lb
 * @brief What users of the SF32LB clocks call beyond the class.
 * @{
 */

/**
 * @brief Keep clk_hpsys, its bus dividers and the DLLs running in deep WFI, for blocks clocked
 * from them.
 *
 * Deep WFI otherwise moves clk_hpsys to HRC48, divides the bus clocks down and stops the DLL
 * outputs. Counted: balance each call with pbl_clk_sf32lb_deepwfi_release().
 *
 * @return 0, or -ENOTSUP where deep WFI cannot keep the DLLs running.
 */
int pbl_clk_sf32lb_deepwfi_hold(void);

/** @brief Release a hold taken with pbl_clk_sf32lb_deepwfi_hold(). */
void pbl_clk_sf32lb_deepwfi_release(void);

/** @} */
