/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Host end of the POSIX ESC: a Linux network interface named with -E, whose EtherCAT frames a
// thread of its own has the firmware end process, with the lock held, and sends back.

//! Whether an interface was given and opened.
bool esc_posix_bottom_attached(void);

//! Takes the lock serializing the ESC memory between the thread and the firmware.
void esc_posix_bottom_lock(void);

//! Releases the lock.
void esc_posix_bottom_unlock(void);

//! Nanoseconds since the process started, on a monotonic clock.
uint64_t esc_posix_bottom_time_ns(void);

//! Has the thread call esc_posix_ready() soon. Any thread.
void esc_posix_bottom_kick(void);

//! Brings the ESC memory to its reset state. Called by the bottom before its thread starts.
void esc_posix_reset(void);

//! Processes a received Ethernet frame in place, with the lock held. Returns whether to send it.
bool esc_posix_process(uint8_t *frame, size_t len);

//! Runs the due SYNC pulses, with the lock held. Returns the time of the next one, in
//! esc_posix_bottom_time_ns() nanoseconds, or UINT64_MAX without one.
uint64_t esc_posix_tick(void);

//! Hands the pending events to the firmware. Called by the bottom without the lock.
void esc_posix_ready(void);
