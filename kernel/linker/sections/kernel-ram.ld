/*
 * SPDX-FileCopyrightText: 2026 Core Devices LLC
 * SPDX-License-Identifier: Apache-2.0
 */

    .kernel_data : ALIGN(32) {
        __data_start = .; /* This is used by the startup in order to initialize the .data section */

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

    .kernel_ro_bss (NOLOAD) : {
        __bss_start = .; /* This is used by the startup in order to initialize the .bss section */

#ifdef CONFIG_USERSPACE
        . = ALIGN(__unpriv_ro_bss_size__);
#endif
        __unpriv_ro_bss_start__ = .;

        *:lib_a-timelocal.o(.bss.*)
        *:lib_a-tzvars.o(.bss.*)

        *(.kernel_unpriv_ro_bss)

#ifdef CONFIG_USERSPACE
        . = __unpriv_ro_bss_start__ + __unpriv_ro_bss_size__;
#endif
    } >RAM

    .kernel_bss (NOLOAD) : {
        *(.freertos_privileged_data)

        *(.bss)
        *(.bss.*)

        *(COMMON)

        __bss_end = .;
    } >RAM
    ASSERT(__bss_end <= __kernel_ram_end__, "Kernel RAM overflows into the RAM reserved after it")

    .kernel_stacks (NOLOAD) : {
        __stacks_start = .;
        *(.stacks .stacks.*)
        __stacks_end = .;
    } >REGION_STACKS

    .stack (NOLOAD) : {
        . = ALIGN(CONFIG_KERNEL_STACK_ALIGN);
        __isr_stack_start__ = .;

        . = . + CONFIG_KERNEL_STACK_GUARD_SIZE + CONFIG_KERNEL_ISR_STACK_SIZE;

        _estack = .;
    } >REGION_ISR_STACK

    /* The heap gets whatever is left. Keep the section empty so the memory
       usage report shows static usage only. */
    .kernel_heap (NOLOAD) : {
        _heap_start = .;
    } >REGION_KERNEL_HEAP
#ifdef CONFIG_KERNEL_HEAP_LOCAL_RAM
    _heap_end = ORIGIN(LOCAL_RAM) + LENGTH(LOCAL_RAM);
    ASSERT(_heap_start <= _heap_end, "The stacks overflow the local RAM")
#else
    _heap_end = __kernel_ram_end__;
    ASSERT(_heap_start <= _heap_end, "Kernel RAM overflows into the RAM reserved after it")
#endif
