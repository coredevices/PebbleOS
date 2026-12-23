# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

# EtherCAT test environment: native builds of the EtherCAT samples on one end of a veth pair, an
# EtherCAT master on the other, in a network namespace of its own. See
# docs/development/tests/ethercat.md.

FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
      clang libclang-rt-dev cmake ninja-build pkg-config libsdl2-dev device-tree-compiler git \
      python3 python3-venv python3-dev gcc iproute2 \
    && rm -rf /var/lib/apt/lists/*

RUN python3 -m venv /opt/venv \
    && /opt/venv/bin/pip install --no-cache-dir \
      kconfiglib PyYAML 'sh<2' packaging pyelftools intelhex pytest pysoem

ENV PATH=/opt/venv/bin:$PATH \
    SDL_VIDEODRIVER=dummy
