/*
 * SPDX-FileCopyrightText: 2026 Core Devices LLC
 * SPDX-License-Identifier: Apache-2.0
 */

    /* An MPU region covers it: 32-byte granularity. */
    .ramfunc : {
        . = ALIGN(32);
        __ramfunc_start = .;
        *(.ramfunc.text .ramfunc.text.*)
        *(.ramfunc.rodata .ramfunc.rodata.*)
#include <ramfunc-objects.ld>
#include <snippets-ramfunc.ld>
        . = ALIGN(32);
        __ramfunc_end = .;
#ifdef CONFIG_XIP
    } >RAM AT>FLASH
#else
    /* Copied to RAM with the image */
    } >RAM
#endif
    __ramfunc_size = __ramfunc_end - __ramfunc_start;
    __ramfunc_load_start = LOADADDR(.ramfunc);
