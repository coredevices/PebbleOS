# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# Wi-Fi test environment: a native build on a mac80211_hwsim radio, against hostapd and
# wpa_supplicant on other radios, in a network namespace of its own. See
# docs/development/tests/wifi.md.

FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
      clang libclang-rt-dev llvm cmake ninja-build pkg-config libsdl2-dev device-tree-compiler git \
      libnl-3-dev libnl-genl-3-dev python3 python3-venv \
      hostapd wpasupplicant iw iproute2 iputils-ping dnsmasq udhcpc \
    && rm -rf /var/lib/apt/lists/*

RUN python3 -m venv /opt/venv \
    && /opt/venv/bin/pip install --no-cache-dir \
      kconfiglib PyYAML 'sh<2' packaging pyelftools intelhex pytest

ENV PATH=/opt/venv/bin:$PATH \
    SDL_VIDEODRIVER=dummy
