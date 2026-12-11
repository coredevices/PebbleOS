# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20)

find_package(PebbleOS REQUIRED HINTS $ENV{PEBBLEOS_BASE})
project(net_bsd_echo)

target_sources(app PRIVATE src/main.c)
# The standard socket headers
target_link_libraries(app PRIVATE pbl_net_bsd)
