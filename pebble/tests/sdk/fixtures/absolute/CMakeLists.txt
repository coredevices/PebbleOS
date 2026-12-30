# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20)
find_package(PebbleSDK REQUIRED HINTS $ENV{PEBBLE_SDK})
project(absolute C)
pebble_app(SOURCES src/c/main.c)

# As a library that was not compiled position independent is.
set_source_files_properties(src/c/main.c PROPERTIES COMPILE_OPTIONS "-fno-pie;-mcmodel=medlow")
