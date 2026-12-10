#!/bin/sh
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# Fuzzes the network stack in the network test container:
# tests/fuzz/net/run.sh [dns|http|mqtt|ppp] [seconds] [libFuzzer arguments], the receive path by
# default, the DNS parser, the HTTP client and server, the MQTT client or the PPP link, or replays
# inputs: tests/fuzz/net/run.sh [dns|http|mqtt|ppp] FILE... The corpus grows in
# build/fuzz-net/corpus[-NAME] and inputs that fail land in build/fuzz-net/artifacts.

set -e

base=$(cd "$(dirname "$0")/../../.." && pwd)
git_dir=$(cd "$base" && cd "$(git rev-parse --git-common-dir)" && pwd)
out=$base/build/fuzz-net

target=fuzz_net_rx
corpus=corpus
seeds=""
case "${1:-}" in
  dns | http | mqtt | ppp)
    target=fuzz_$1
    corpus=corpus-$1
    seeds=--$1
    shift
    ;;
esac

if [ $# -gt 0 ] && [ -f "$1" ]; then
  mode=replay
  files=""
  for f in "$@"; do
    files="$files $(cd "$(dirname "$f")" && pwd)/$(basename "$f")"
  done
  set -- $files
else
  mode=fuzz
  seconds=${1:-60}
  [ $# -gt 0 ] && shift
fi

mkdir -p "$out/$corpus" "$out/artifacts"
docker build -q -t pbl-net-test "$base/tests/conformance/net" > /dev/null

exec docker run --rm -v "$base:$base" -v "$git_dir:$git_dir" -w "$base" \
  pbl-net-test sh -c '
    set -e
    mode=$1 seconds=$2 out=$3 target=$4 corpus=$5 seeds=$6
    shift 6
    cmake -G Ninja -S tests/fuzz/net -B /tmp/fuzz -DCMAKE_C_COMPILER=clang > /dev/null
    ninja -C /tmp/fuzz > /dev/null
    if [ "$mode" = replay ]; then
      exec /tmp/fuzz/$target "$@"
    fi
    python3 tests/fuzz/net/seeds.py $seeds /tmp/seeds
    exec /tmp/fuzz/$target -max_total_time="$seconds" -max_len=4096 -print_final_stats=1 \
      -artifact_prefix="$out/artifacts/" "$@" "$out/$corpus" /tmp/seeds
  ' sh "$mode" "${seconds:-0}" "$out" "$target" "$corpus" "$seeds" "$@"
