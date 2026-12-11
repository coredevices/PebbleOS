# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from pbl.commands.test import coverage_summary

TRACEFILE = """\
TN:
SF:/src/drivers/i2c/class.c
FNF:4
FNH:3
LF:10
LH:5
end_of_record
SF:/src/drivers/i2c/sim.c
FNF:2
FNH:2
LF:10
LH:10
end_of_record
SF:/src/kernel/sched.c
FNF:0
FNH:0
LF:0
LH:0
end_of_record
"""


def test_total_and_areas():
    summary = coverage_summary(TRACEFILE.splitlines(), "/src")

    assert "| **Total** | 75.0% (15/20) | 83.3% (5/6) |" in summary
    assert "| `drivers/i2c` | 75.0% (15/20) | 83.3% (5/6) |" in summary
    assert "| `kernel` | - | - |" in summary


def test_empty():
    summary = coverage_summary([], "/src")

    assert "| **Total** | - | - |" in summary
