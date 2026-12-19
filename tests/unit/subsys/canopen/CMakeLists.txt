# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The dictionary is generated at configure time: the test objects are built
# from the top-level directory, which cannot see this one's custom commands.
set(od_dir ${CMAKE_CURRENT_BINARY_DIR}/od)
file(MAKE_DIRECTORY ${od_dir})
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/od.yaml ${PBL_BASE}/tools/cmake/canopen_od.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/cia402.yaml ${CMAKE_CURRENT_SOURCE_DIR}/storage.yaml
  ${CMAKE_CURRENT_SOURCE_DIR}/coe.yaml ${PBL_BASE}/tools/cmake/ethercat_sii.py)
foreach(name od cia402 storage coe)
  execute_process(
    COMMAND ${PYTHON_EXECUTABLE} ${PBL_BASE}/tools/cmake/canopen_od.py
            ${CMAKE_CURRENT_SOURCE_DIR}/${name}.yaml --name ${name} --source ${name}.yaml
            --c ${od_dir}/${name}.c --h ${od_dir}/${name}.h
    COMMAND_ERROR_IS_FATAL ANY
  )
endforeach()

set(canopen_sources
    subsys/canopen/can.c
    subsys/canopen/canopen.c
    subsys/canopen/emcy.c
    subsys/canopen/od.c
    subsys/canopen/pdo.c
    subsys/canopen/pdo_map.c
    subsys/canopen/sdo.c
    tests/unit/subsys/canopen/canopen_test.c
    drivers/can/can.c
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
)

set(canopen_includes
    kernel
    kernel/arch
    kernel/arch/posix/include
    subsys/canopen
    ${od_dir}
)

set(canopen_defines
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_KERNEL_IDLE_STACK_SIZE=1024
    CONFIG_CANOPEN=1
    CONFIG_CANOPEN_CAN=1
    CONFIG_CANOPEN_LOG_LEVEL=0
    CONFIG_CANOPEN_THREAD_PRIO=3
    CONFIG_CANOPEN_THREAD_STACK_SIZE=65536
    CONFIG_CANOPEN_RX_QUEUE_SIZE=16
    CONFIG_CANOPEN_TX_QUEUE_SIZE=32
    CONFIG_CANOPEN_SDO_TIMEOUT_MS=1000
    CONFIG_CANOPEN_EMCY_ACTIVE=8
    CONFIG_CANOPEN_EMCY_QUEUE=4
)

pbl_unit_test(test_canopen
  SOURCES ${canopen_sources} ${od_dir}/od.c
  INCLUDES ${canopen_includes}
  DEFINES ${canopen_defines}
)

pbl_unit_test(test_cia402
  SOURCES ${canopen_sources} subsys/canopen/cia402.c ${od_dir}/cia402.c
  INCLUDES ${canopen_includes}
  DEFINES ${canopen_defines} CONFIG_CANOPEN_CIA402=1
)

pbl_unit_test(test_storage
  MODULES settings
  SOURCES ${canopen_sources} subsys/canopen/storage.c ${od_dir}/storage.c
  INCLUDES ${canopen_includes}
  DEFINES ${canopen_defines} CONFIG_CANOPEN_STORAGE=1 CONFIG_CANOPEN_STORAGE_SIZE=4096
)

pbl_unit_test(test_coe
  SOURCES
    subsys/canopen/canopen.c
    subsys/canopen/coe.c
    subsys/canopen/emcy.c
    subsys/canopen/od.c
    subsys/canopen/pdo_map.c
    subsys/canopen/sdo.c
    subsys/ethercat/ethercat.c
    drivers/esc/esc.c
    tests/unit/subsys/ethercat/esc_fake.c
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
    ${od_dir}/coe.c
  INCLUDES ${canopen_includes} tests/unit/subsys/ethercat
  DEFINES
    CONFIG_DEVICE_LOG_LEVEL=0
    CONFIG_KERNEL_IDLE_STACK_SIZE=1024
    CONFIG_CANOPEN=1
    CONFIG_CANOPEN_ETHERCAT=1
    CONFIG_CANOPEN_ETHERCAT_PDO_ENTRIES=8
    CONFIG_CANOPEN_LOG_LEVEL=0
    CONFIG_CANOPEN_THREAD_PRIO=3
    CONFIG_CANOPEN_THREAD_STACK_SIZE=65536
    CONFIG_CANOPEN_SDO_TIMEOUT_MS=1000
    CONFIG_CANOPEN_EMCY_ACTIVE=8
    CONFIG_ETHERCAT=1
    CONFIG_ETHERCAT_LOG_LEVEL=0
    CONFIG_ETHERCAT_THREAD_PRIO=3
    CONFIG_ETHERCAT_THREAD_STACK_SIZE=65536
    CONFIG_ETHERCAT_MBX_SIZE_MAX=128
    CONFIG_ETHERCAT_MBX_QUEUE=4
    CONFIG_ETHERCAT_MBX_HANDLERS=2
    CONFIG_ETHERCAT_PD_SIZE_MAX=16
    CONFIG_ETHERCAT_DC_CYCLE_MIN_US=500
    CONFIG_ETHERCAT_WD_POLL_MS=10
)
