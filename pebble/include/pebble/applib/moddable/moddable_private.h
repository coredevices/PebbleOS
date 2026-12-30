/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

//! Releases what the last app left open in the kernel. Call on Main, once the app is gone.
void moddable_app_cleanup(void);
