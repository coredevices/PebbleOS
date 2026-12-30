# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import re
import time

import numpy as np
import pytest
from pebble_harness.ui import Ui

pytestmark = [
    pytest.mark.application("pebble/apps/prf"),
    pytest.mark.device_types("hardware"),
]

# Limits from the PRF release checklist, at NOMINAL_VOLTAGE_MV.
NOMINAL_VOLTAGE_MV = 3800
CONNECTED_MAX_UA = 550
MEASURE_S = 30

# The backlight stays on 3 s after a press, then fades out over 0.5 s.
BACKLIGHT_ON_S = (3.0, 4.0)
BACKLIGHT_IDLE_S = 6
BACKLIGHT_PRESS_AT_S = 1
BACKLIGHT_MEASURE_S = 7
# Long enough to flatten radio events, which can draw more than the backlight
SMOOTHING_S = 0.1
# Where the backlight is fully on, from the press
BACKLIGHT_LIT_S = (0.5, 2.5)

# Booting at this VBAT, the fuel gauge estimates under 5%: PRF's low battery.
LOW_BATTERY_MV = 3500
# Boards whose battery model reaches 5% lower
LOW_BATTERY_MV_BOARD = {
    "asterix": 3300,
}
# The fuel gauge's first reading after boot, within this of the PPK2's.
BATTERY_LOG = r"Percent: \d+, V: (-?\d+) mV"
VBAT_TOLERANCE_MV = 100
VBAT_ATTEMPTS = 3


@pytest.fixture(autouse=True)
def nominal_voltage(power):
    if power.supply.voltage_mv != NOMINAL_VOLTAGE_MV:
        pytest.skip(f"limits are for {NOMINAL_VOLTAGE_MV} mV")


def _record(record_property, measurement, limit_ua):
    for key, value in measurement.summary().items():
        record_property(key, value)
    record_property("limit_ua", limit_ua)
    print(measurement)


def test_connected(dut, phones, power, record_property):
    dut.reset()
    phone = phones().connect()
    m = power.measure_idle("connected", seconds=MEASURE_S)
    assert phone.watch_version().is_recovery
    _record(record_property, m, CONNECTED_MAX_UA)
    assert m.mean_ua <= CONNECTED_MAX_UA, m


def _on_time_s(samples, sample_rate_hz):
    """How long the backlight stays on from the press: the current above
    halfway between before the press and fully lit."""
    window = int(SMOOTHING_S * sample_rate_hz)
    smooth = np.convolve(samples, np.ones(window) / window, mode="valid")
    press = int(BACKLIGHT_PRESS_AT_S * sample_rate_hz)
    lit = smooth[press + int(BACKLIGHT_LIT_S[0] * sample_rate_hz) :][
        : int((BACKLIGHT_LIT_S[1] - BACKLIGHT_LIT_S[0]) * sample_rate_hz)
    ]
    threshold = (np.median(smooth[:press]) + np.median(lit)) / 2
    above = smooth[press:] > threshold
    start = int(np.argmax(above))
    if not above[start]:
        return 0.0
    off = np.flatnonzero(~above[start:])
    end = start + int(off[0]) if len(off) else len(above)
    return (end - start) / sample_rate_hz


def test_backlight_timeout(dut, power, record_property):
    time.sleep(BACKLIGHT_IDLE_S)
    with power.measure("backlight") as m:
        time.sleep(BACKLIGHT_PRESS_AT_S)
        dut.prompt(dut.command("click", button=1))
        time.sleep(BACKLIGHT_MEASURE_S - BACKLIGHT_PRESS_AT_S)
    on_s = _on_time_s(m.samples, m.sample_rate_hz)
    record_property("backlight_on_s", on_s)
    low, high = BACKLIGHT_ON_S
    assert low <= on_s <= high, f"backlight on for {on_s:.2f} s"


def _boot_at(dut, power, voltage_mv):
    """Reset the watch until it reads ``voltage_mv``, re-applying it if the
    supply did not; the log mark of that boot."""
    for _ in range(VBAT_ATTEMPTS):
        power.supply.set_voltage(voltage_mv)
        since = dut.logs.mark()
        dut.reset()
        record = dut.wait_for_log(BATTERY_LOG, 30, since)
        vbat_mv = int(re.search(BATTERY_LOG, str(record)).group(1))
        if abs(vbat_mv - voltage_mv) <= VBAT_TOLERANCE_MV:
            return since
    pytest.fail(f"VBAT reads {vbat_mv} mV with the supply at {voltage_mv} mV")


def test_low_battery(dut, build, power):
    try:
        since = _boot_at(
            dut, power, LOW_BATTERY_MV_BOARD.get(build.board, LOW_BATTERY_MV)
        )
        dut.wait_for_log(r"Battery low: enter low power mode", 60, since)
        assert "Low Power App" in Ui(dut).window_stack()
    finally:
        power.supply.set_voltage(NOMINAL_VOLTAGE_MV)
        dut.reset()
