#!/bin/sh
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# Runs the network tests in their container: ./tests/conformance/net/run.sh [pytest arguments]

set -e

base=$(cd "$(dirname "$0")/../../.." && pwd)
git_dir=$(cd "$base" && cd "$(git rev-parse --git-common-dir)" && pwd)

docker build -q -t pbl-net-test "$base/tests/conformance/net" > /dev/null

# The device rule is for the kernel's PPP driver, which the PPP tests are skipped without
exec docker run --rm --cap-add NET_ADMIN --cap-add SYS_ADMIN --device /dev/net/tun \
  --device-cgroup-rule 'c 108:0 rwm' \
  --sysctl net.ipv6.conf.all.disable_ipv6=0 --sysctl net.ipv6.conf.all.forwarding=1 \
  -v "$base:$base" -v "$git_dir:$git_dir" -v pbl-net-test-build:/build \
  -w "$base/tests/conformance/net" -e PEBBLEOS_BASE="$base" -e NET_TEST_BUILD=/build \
  pbl-net-test sh -c 'git config --global --add safe.directory "*" && pytest "$@"' pytest "$@"
