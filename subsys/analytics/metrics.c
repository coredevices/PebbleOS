/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/analytics/analytics.h>

// OS

// Battery & Power

// Hardware I/O

// CPU usage

// Per-task CPU usage

// Accelerometer

// Notifications, phone calls, etc.

// Modes

// Watchface

// File system

// NOR Flash

// RAM

// BLE
PBL_ANALYTICS_METRIC_DEFINE_TIMER(ble_conn_itvl_max_time_ms);
// BLE disconnect reason counters (HCI status code, see nimble/ble.h:ble_error_codes)

// Settings

// Application

// Connectivity

// Appended in record version 3. The conn-interval time buckets classify by
// interval only, so a link stuck at slave latency 0 is indistinguishable from
// one at latency 3 despite ~4x the radio duty; track latency-0 time directly.
// Counted once per boot, on the first heartbeat, when the previous reboot
// reason is in the error family (RebootReasonCode_Watchdog and above).
// Battery temperature (mC at the fuel gauge); 0 on platforms without a
// temperature source.
// Connected time at an interval outside every entry of the desired-params
// table (e.g. a central-imposed 7.5 ms interval); previously misbucketed
// into ble_conn_itvl_max_time_ms.
// Bitmask of driver init failures this boot, see pbl_analytics_drv_init_fail_flag.
PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(drv_init_fail_flags);
// Lowest SOC observed since the previous heartbeat; hourly snapshots miss
// brief deep discharges (brownout-depth dips).
// Touchdowns latched non-navigational by the interaction session gate
// (unarmed contact on the idle watchface): the accidental-touch measure.
// Display frames flushed and time spent flushing them (from update kickoff to
// completion) since the previous heartbeat.
// Time the touch controller spent in active scan, estimated from the wake
// window following each interrupt.
