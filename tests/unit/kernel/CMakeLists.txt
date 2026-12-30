# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_kernel
  SOURCES
    kernel/tick.c
    kernel/time.c
    kernel/timer.c
    kernel/work.c
    kernel/sched.c
    kernel/thread.c
    kernel/mutex.c
    kernel/sem.c
    kernel/msgq.c
    kernel/poll.c
    kernel/irq.c
    kernel/debug.c
    kernel/arch/posix/arch.c
    kernel/arch/posix/cycle.c
    kernel/arch/posix/test.c
    kernel/timekeeping.c
    kernel/wallclock.c
    drivers/base/device.c
    drivers/timer/timer.c
  INCLUDES
    kernel
    kernel/arch
    kernel/arch/posix/include
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_KERNEL_IDLE_STACK_SIZE=1024
)

pbl_unit_test(test_timekeeping
  SOURCES
    kernel/idle.c
    kernel/timekeeping.c
    drivers/base/device.c
    drivers/timer/timer.c
  INCLUDES
    kernel
    kernel/arch
    kernel/arch/posix/include
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_CPU_IDLE=1
    CONFIG_SOC_HAS_IDLE_STATES=1
)

pbl_unit_test(test_idle
  SOURCES
    kernel/idle.c
  INCLUDES
    kernel
    kernel/arch
    kernel/arch/posix/include
  DEFINES
    CONFIG_CPU_IDLE=1
    CONFIG_SOC_HAS_IDLE_STATES=1
)

pbl_unit_test(test_mmio)

pbl_unit_test(test_kernel_sys_work
  SOURCES
    kernel/sys_work.c
    kernel/tick.c
    kernel/time.c
    kernel/timer.c
    kernel/work.c
    kernel/sched.c
    kernel/thread.c
    kernel/mutex.c
    kernel/sem.c
    kernel/msgq.c
    kernel/poll.c
    kernel/irq.c
    kernel/debug.c
    kernel/arch/posix/arch.c
    kernel/arch/posix/cycle.c
    kernel/arch/posix/test.c
    kernel/timekeeping.c
    kernel/wallclock.c
    drivers/base/device.c
    drivers/timer/timer.c
  INCLUDES
    kernel
    kernel/arch
    kernel/arch/posix/include
  DEFINES
    CONFIG_KERNEL_SYS_WORKQ=1
    CONFIG_KERNEL_SYS_WORKQ_BOOST_PRIO=3
    CONFIG_KERNEL_SYS_WORKQ_CALLS=30
    CONFIG_KERNEL_SYS_WORKQ_CALL_TIMEOUT_MS=3000
    CONFIG_KERNEL_SYS_WORKQ_PRIO=1
    CONFIG_KERNEL_SYS_WORKQ_STACK_SIZE=4096
    CONFIG_KERNEL_SYS_WORKQ_HIGH=1
    CONFIG_KERNEL_SYS_WORKQ_HIGH_CALLS=5
    CONFIG_KERNEL_SYS_WORKQ_HIGH_CALL_TIMEOUT_MS=50
    CONFIG_KERNEL_SYS_WORKQ_HIGH_PRIO=4
    CONFIG_KERNEL_SYS_WORKQ_HIGH_STACK_SIZE=1380
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_KERNEL_IDLE_STACK_SIZE=1024
)

pbl_unit_test(test_scratch
  SOURCES
    kernel/scratch.c
  DEFINES
    CONFIG_SCRATCH_HEAP_SIZE=65536
)

pbl_unit_test(test_print
  SOURCES
    kernel/print.c
  DEFINES
    CONFIG_KERNEL_PRINT_BUFFER_SIZE=128
)

pbl_unit_test(test_timezone
  SOURCES
    kernel/timezone.c
)

pbl_unit_test(test_mpu_region
  SOURCES
    kernel/mpu_region.c
)

pbl_unit_test(test_kernel_malloc
  SOURCES
    kernel/malloc.c
  INCLUDES
    kernel
    kernel/arch
)

pbl_unit_test(test_reboot
  SOURCES
    kernel/reboot.c
  INCLUDES
    kernel
    kernel/arch
  DEFINES
    CONFIG_ARCH_HAS_RESET=1
)

pbl_unit_test(test_reboot_soc
  SOURCE test_reboot.c
  SOURCES
    kernel/reboot.c
  INCLUDES
    kernel
    kernel/arch
  DEFINES
    CONFIG_SOC_HAS_POWER_OFF=1
    CONFIG_SOC_HAS_RESET=1
)

pbl_unit_test(test_fatal
  SOURCES
    kernel/fatal.c
)

pbl_unit_test(test_syscall
  SOURCES
    kernel/syscall.c
  INCLUDES
    kernel
    kernel/arch
)

pbl_unit_test(test_syscall_user
  SOURCE test_syscall.c
  SOURCES
    kernel/syscall.c
  INCLUDES
    kernel
    kernel/arch
  DEFINES
    CONFIG_USERSPACE=1
  COMPILE_OPTIONS
    -include ${CMAKE_CURRENT_SOURCE_DIR}/syscall_user.h
)

# Without CONFIG_ARCH_POSIX, to also run the C entry of devices.
pbl_unit_test(test_kernel_init
  SOURCES
    kernel/init.c
  INCLUDES
    kernel
    kernel/arch
  OVERRIDES
    version
  DEFINES
    # The linker script's symbols, under names the host's runtime does not use
    __data_load_start=test__data_load_start
    __data_start=test__data_start
    __data_end=test__data_end
    __ramfunc_load_start=test__ramfunc_load_start
    __ramfunc_start=test__ramfunc_start
    __ramfunc_end=test__ramfunc_end
    __bss_start=test__bss_start
    __bss_end=test__bss_end
    __stacks_start=test__stacks_start
    __stacks_end=test__stacks_end
    __nocache_start=test__nocache_start
    __nocache_end=test__nocache_end
    CONFIG_CONSOLE=1
    CONFIG_KERNEL_MAIN_STACK_SIZE=1024
    CONFIG_KERNEL_MAIN_THREAD_PRIO=3
    CONFIG_KERNEL_NOCACHE=1
    CONFIG_MPU=1
    CONFIG_RAMFUNC=1
    CONFIG_TASK_WDT=1
    CONFIG_XIP=1
)
