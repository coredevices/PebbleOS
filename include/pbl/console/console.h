/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/section.h>

/**
 * @defgroup console Console
 * @ingroup subsys
 * @brief Plain text console on the board's console port: logs, the shell and framed binary data.
 * @{
 */

//! Set the port up for polled output, before the device model is initialized, and make it the
//! output of pbl_print(). Called by the kernel.
void pbl_console_early_init(void);

//! Hold other users of the port back, recursively. Does nothing in interrupt context, or with
//! interrupts or the scheduler locked.
void pbl_console_lock(void);
void pbl_console_unlock(void);

//! Write a character to the port without waiting for it to go out, without taking the lock.
void pbl_console_putchar(char c);

//! Wait for what was written to go out.
void pbl_console_flush(void);

//! Send what is queued and write polled from then on, for code that stops the system.
void pbl_console_panic(void);

//! Write to the port without taking the lock, for use in fault handlers and between
//! pbl_console_log_begin() and pbl_console_log_end().
void pbl_console_write_raw(const char *data, size_t len);

//! Write to the port under the lock.
void pbl_console_write(const char *data, size_t len);

//! Start a log line, moving the shell's input line out of the way.
void pbl_console_log_begin(void);

//! End a log line, bringing the shell's input line back.
void pbl_console_log_end(void);

#ifdef CONFIG_CONSOLE_INPUT
//! Start taking input, once the system can handle commands.
void pbl_console_enable_prompt(void);

//! Take input or not, e.g. while the port is used for something else.
void pbl_console_set_rx_enabled(bool enabled);
#endif

/**
 * @brief Largest frame payload, in bytes.
 *
 * Binary data travels in frames between text lines, as @c ESC @c _, a channel character, the
 * base64 of the sequence number, payload and CRC-32, then @c ESC and a backslash. The CRC-32
 * covers the channel, sequence number and payload. A sender repeats a frame until it is
 * acknowledged, one at a time, with a sequence number that changes per frame. Sequence number 0
 * is for frames nobody acknowledges or waits for.
 */
#define PBL_CONSOLE_FRAME_MTU 512

/** @brief Frame channel of the Pebble protocol. */
#define PBL_CONSOLE_CHANNEL_PP 'P'

/**
 * @brief Send a frame. Not for interrupt context.
 *
 * @param channel Channel character.
 * @param seq Sequence number, 0 for a frame nobody acknowledges.
 * @param data Payload.
 * @param len Length of @p data in bytes, at most @ref PBL_CONSOLE_FRAME_MTU.
 */
void pbl_console_frame_send(char channel, uint8_t seq, const void *data, size_t len);

/** @brief Receiver of the frames of a channel. */
struct pbl_console_channel {
  /** Channel character. */
  char channel;
  /** Called with the payload of each new frame on the channel, from the system work queue. */
  void (*receive)(const void *payload, size_t len);
  /**
   * Called with the sequence number of every acknowledgment from the host, from the
   * high-priority system work queue. Optional.
   */
  void (*ack)(uint8_t seq);
};

/**
 * @brief Define the receiver of the frames of a channel.
 *
 * @param _name Name of the receiver.
 * @param _channel Channel character.
 * @param _receive Function called with the payload of each new frame on the channel.
 * @param _ack Function called with every acknowledgment from the host, or @c NULL.
 */
#define PBL_CONSOLE_CHANNEL_DEFINE(_name, _channel, _receive, _ack)                         \
  static const struct pbl_console_channel pbl_console_channel_##_name PBL_ITERABLE_SECTION( \
      const struct pbl_console_channel, con_channels,                                       \
      #_name) = {.channel = (_channel), .receive = (_receive), .ack = (_ack)}

/** @} */
