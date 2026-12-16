# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20)
find_package(PebbleSDK REQUIRED HINTS $ENV{PEBBLE_SDK})
project(package C)
pebble_package(SOURCES src/c/fixture.c HEADERS include/fixture.h)
target_include_directories(package INTERFACE include)
