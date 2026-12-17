/*
 * SPDX-FileCopyrightText: 2026 Core Devices LLC
 * SPDX-License-Identifier: Apache-2.0
 */

    .kernel_data : ALIGN(32) {
        __data_start = .; /* This is used by the startup in order to initialize the .data section */

        /* The Chat app's UI was an SDK app; it resets these on every launch (chat_app.c). */
        __chat_ui_data_start = .;
        *chat_ui.c.obj(.data .data.*)
        __chat_ui_data_end = .;

        *(.data)
        *(.data.*)

        . = ALIGN(8);
        __data_end = .;
#ifdef CONFIG_XIP
    } >RAM AT>FLASH
#else
    /* Copied to RAM with the image */
    } >RAM
#endif
    __data_load_start = LOADADDR(.kernel_data);
    __chat_ui_data_load = __data_load_start + (__chat_ui_data_start - __data_start);
