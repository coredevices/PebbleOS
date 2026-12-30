#!/bin/sh
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# Runs the CANopen tests in their container: ./tests/conformance/canopen/run.sh [pytest arguments]

set -e

base=$(cd "$(dirname "$0")/../../.." && pwd)
git_dir=$(cd "$base" && cd "$(git rev-parse --git-common-dir)" && pwd)
# A build volume per checkout, as CMake caches are tied to their source directory
volume=pbl-canopen-test-build-$(printf '%s' "$base" | cksum | cut -d' ' -f1)

docker build -q -t pbl-canopen-test "$base/tests/conformance/canopen" > /dev/null

exec docker run --rm --cap-add NET_ADMIN \
  -v "$base:$base" -v "$git_dir:$git_dir" -v "$volume:/build" \
  -w "$base/tests/conformance/canopen" -e PEBBLEOS_BASE="$base" -e CANOPEN_TEST_BUILD=/build \
  pbl-canopen-test sh -c 'git config --global --add safe.directory "*" && pytest "$@"' pytest "$@"
