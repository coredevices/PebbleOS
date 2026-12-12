/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/bluetooth/handsfree.h>

/* Checks the microphone and the speaker, and takes the synchronous data of the host. */
int pbl_bt_handsfree__audio_init(const struct pbl_bt_handsfree_config *config);

/* Starts the streams at the rate of the call and at their gains, with the counters at zero. */
int pbl_bt_handsfree__audio_start(bool wideband);

void pbl_bt_handsfree__audio_stop(void);

/* Sets the speaker gain that goes with a volume, now if the streams run. */
void pbl_bt_handsfree__audio_set_volume(uint8_t gain);

/* Sets the microphone gain that goes with a gain of the profile, now if the streams run. */
void pbl_bt_handsfree__audio_set_mic_gain(uint8_t gain);

#ifdef CONFIG_BT_HANDSFREE_AEC
void pbl_bt_handsfree__audio_set_aec(bool on);

bool pbl_bt_handsfree__audio_get_aec(void);
#endif

/* Fills in what the audio knows of the status. */
void pbl_bt_handsfree__audio_get_status(struct pbl_bt_handsfree_status *status);

#ifdef CONFIG_BT_HANDSFREE_SHELL
/* The shell looks at, or replaces, what came from the peer and what goes to it. */
void pbl_bt_handsfree__shell_received(int16_t *samples, size_t count, uint32_t rate);
void pbl_bt_handsfree__shell_captured(int16_t *samples, size_t count, uint32_t rate);

const struct pbl_bt_handsfree_config *pbl_bt_handsfree__config(void);
#endif
