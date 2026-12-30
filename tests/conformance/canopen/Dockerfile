# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# CANopen test environment: native builds of the CANopen samples on a virtual CAN interface,
# against the masters of the samples, in a network namespace of its own. The host kernel needs
# the vcan module. See docs/development/tests/canopen.md.

FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
      clang libclang-rt-dev cmake ninja-build pkg-config libsdl2-dev device-tree-compiler git \
      python3 python3-venv iproute2 can-utils \
    && rm -rf /var/lib/apt/lists/*

RUN python3 -m venv /opt/venv \
    && /opt/venv/bin/pip install --no-cache-dir \
      kconfiglib PyYAML 'sh<2' packaging pyelftools intelhex pytest python-can canopen

ENV PATH=/opt/venv/bin:$PATH \
    SDL_VIDEODRIVER=dummy
