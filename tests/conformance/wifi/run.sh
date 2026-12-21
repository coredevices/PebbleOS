#!/bin/sh
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# Runs the Wi-Fi tests in their container: ./tests/conformance/wifi/run.sh [pytest arguments]

set -e

if [ ! -d /sys/module/mac80211_hwsim ]; then
  echo "mac80211_hwsim is not loaded: modprobe mac80211_hwsim radios=0" >&2
  exit 1
fi

base=$(cd "$(dirname "$0")/../../.." && pwd)
git_dir=$(cd "$base" && cd "$(git rev-parse --git-common-dir)" && pwd)

docker build -q -t pbl-wifi-test "$base/tests/conformance/wifi" > /dev/null

exec docker run --rm --cap-add NET_ADMIN \
  -v "$base:$base" -v "$git_dir:$git_dir" -v pbl-wifi-test-build:/build \
  -w "$base/tests/conformance/wifi" -e PEBBLEOS_BASE="$base" -e WIFI_TEST_BUILD=/build \
  pbl-wifi-test sh -c 'git config --global --add safe.directory "*" && pytest "$@"' pytest "$@"
