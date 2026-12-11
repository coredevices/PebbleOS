# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20)

find_package(PebbleOS REQUIRED HINTS $ENV{PEBBLEOS_BASE})
project(net_test)

target_sources(app PRIVATE src/bsd.c src/main.c)
target_link_libraries(app PRIVATE pbl_net_bsd)
