# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# Network test environment: a native build of the stack on a TAP interface, against the host
# stack and its tools, in a network namespace of its own. See docs/development/tests/network.md.

FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
      clang libclang-rt-dev llvm cmake ninja-build pkg-config libsdl2-dev device-tree-compiler git \
      python3 python3-venv \
      iproute2 iputils-ping ndisc6 tcpdump radvd dnsmasq chrony netcat-openbsd iperf3 \
      mosquitto mosquitto-clients ppp socat \
    && rm -rf /var/lib/apt/lists/*

RUN python3 -m venv /opt/venv \
    && /opt/venv/bin/pip install --no-cache-dir \
      kconfiglib PyYAML 'sh<2' packaging pyelftools intelhex pytest scapy cryptography zeroconf

ENV PATH=/opt/venv/bin:$PATH \
    SDL_VIDEODRIVER=dummy
