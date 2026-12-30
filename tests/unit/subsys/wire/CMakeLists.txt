# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

pbl_unit_test(test_wire
  SOURCES
    subsys/wire/wire.c
    kernel/tick.c
    kernel/time.c
    kernel/sched.c
    kernel/timer.c
    kernel/thread.c
    kernel/work.c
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
    CONFIG_WIRE_USER_SUBSCRIBERS_MAX=64
)
