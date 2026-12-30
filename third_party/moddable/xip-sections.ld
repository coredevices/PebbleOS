/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

    /* pbl_user_call enters this dispatcher with app MPU permissions. */
    .alloy_unprivileged : {
        KEEP(*liblibxs.a:*(.text.prv_invoke_unprivileged))
    } > FLASH

    ASSERT(SIZEOF(.alloy_unprivileged) > 0,
           "Alloy FFI dispatcher must remain in internal flash")

    .alloy : {
        __alloy_start__ = .;
        EXCLUDE_FILE (*xsPlatform.c.obj) *liblibxs.a:*(
            .text .text.* .rodata .rodata.* .constdata* .flash .flash.*
            .data.xsram .data.xsram.*)
        . = ALIGN(4);
        __alloy_end__ = .;
    } > ALLOY

    .alloy_crc (READONLY) : ALIGN(4) {
        __alloy_crc__ = .;
        LONG(0)
    } > FLASH

    .alloy_resources (READONLY) : ALIGN(4) {
        __alloy_resource_version__ = .;
        LONG(0)
        LONG(0)
        __alloy_resource_id__ = .;
        LONG(0)
    } > FLASH

    ASSERT(xsbug_protocol_msg_callback >= ORIGIN(FLASH) &&
           xsbug_protocol_msg_callback < ORIGIN(FLASH) + LENGTH(FLASH),
           "xsbug callback must remain in internal flash")
