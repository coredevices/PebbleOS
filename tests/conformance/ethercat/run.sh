#!/bin/sh
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# Runs the EtherCAT tests in their container: ./tests/conformance/ethercat/run.sh [pytest arguments]

set -e

base=$(cd "$(dirname "$0")/../../.." && pwd)
git_dir=$(cd "$base" && cd "$(git rev-parse --git-common-dir)" && pwd)
# A build volume per checkout, as CMake caches are tied to their source directory
volume=pbl-ethercat-test-build-$(printf '%s' "$base" | cksum | cut -d' ' -f1)

docker build -q -t pbl-ethercat-test "$base/tests/conformance/ethercat" > /dev/null

exec docker run --rm --cap-add NET_ADMIN --cap-add NET_RAW \
  -v "$base:$base" -v "$git_dir:$git_dir" -v "$volume:/build" \
  -w "$base/tests/conformance/ethercat" -e PEBBLEOS_BASE="$base" -e ETHERCAT_TEST_BUILD=/build \
  pbl-ethercat-test sh -c 'git config --global --add safe.directory "*" && pytest "$@"' pytest "$@"
