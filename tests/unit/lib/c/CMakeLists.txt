# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# The firmware's printf replaces the host's in the whole test binary. It
# formats pointers as 32 bits, as on the devices.
pbl_unit_test(test_vsnprintf
  SOURCES
    lib/c/newlib/vsnprintf.c
  COMPILE_OPTIONS
    -fno-builtin
    -Wno-pointer-to-int-cast
    -Wno-deprecated-declarations
)
