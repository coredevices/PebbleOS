# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20)
find_package(PebbleSDK REQUIRED HINTS $ENV{PEBBLE_SDK})
project(app C)
# A setting of the project's own, as the build for another ABI has to get it.
set(FIXTURE_DIR "" CACHE PATH "A directory of the fixture")
# And what each build finds for itself.
find_path(FIXTURE_FOUND main.c PATHS ${CMAKE_SOURCE_DIR}/src/c NO_DEFAULT_PATH)
pebble_app(SOURCES src/c/main.c)
