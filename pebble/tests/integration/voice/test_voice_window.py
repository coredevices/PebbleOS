# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The dictation window, opened by the Voice Demo app."""

import struct
import time

import pytest
from harness.fixtures import dut_scope_within
from pebble_harness.ui import Button
from pebble_harness.voice import VoicePhone

pytestmark = [
    pytest.mark.requires_config("CONFIG_DEMO_APP_VOICE_DEMO", "CONFIG_AUDIO_SIM_MIC"),
    pytest.mark.device_types("qemu"),
]

VOICE_DEMO_UUID = "5c0e6a41-2b8d-4f2e-9a37-1dc4806b52f3"
VOICE_WINDOW = "Voice Window"
QEMU_PROTOCOL_MIC_AUDIO = 14
# 50 ms of a 400 Hz square wave at 16 kHz, which the detector takes for speech
SPEECH = struct.pack("<800h", *[8000 if i % 40 < 20 else -8000 for i in range(800)])
SPEECH_CHUNK_S = 0.05
SPEECH_S = 1.0
SILENCE_S = 2.5
RECORDING_LIMIT_S = 15.0
UNFOLD_S = 0.8


@pytest.fixture(scope=dut_scope_within("module"))
def voice(dut):
    """The phone; one for the module, as it cannot be unregistered."""
    return VoicePhone(dut.protocol)


@pytest.fixture
def session(ui, voice):
    """A dictation that is recording."""
    since = len(voice.sessions)
    ui.launch_app(VOICE_DEMO_UUID)
    ui.wait_idle()
    ui.press(Button.SELECT)
    session = voice.wait_session(since=since)
    voice.wait_frames(session, 1)
    time.sleep(UNFOLD_S)
    assert ui.top_window() == VOICE_WINDOW
    yield session
    ui.go_home()


def speak(dut):
    from libpebble2.communication.transports.qemu import (
        MessageTargetQemu,
        QemuTransport,
    )

    transport = QemuTransport("127.0.0.1", dut.pebble_port)
    transport.connect()
    try:
        for _ in range(int(SPEECH_S / SPEECH_CHUNK_S)):
            transport.send_packet(
                SPEECH, MessageTargetQemu(protocol=QEMU_PROTOCOL_MIC_AUDIO, raw=True)
            )
            time.sleep(SPEECH_CHUNK_S)
    finally:
        transport.socket.close()
    return time.monotonic()


def test_silence_ends_recording(dut, voice, session):
    quiet_at = speak(dut)
    voice.wait_stopped(session)
    assert session.stopped_at - quiet_at == pytest.approx(SILENCE_S, abs=0.7)


def test_locked_recording_goes_on(dut, ui, voice, session, test_results_dir):
    ui.screenshot().save(f"{test_results_dir}/recording.png")
    ui.press(Button.UP)
    time.sleep(0.3)
    ui.screenshot().save(f"{test_results_dir}/locked.png")
    speak(dut)
    time.sleep(SILENCE_S + 1.5)
    assert session.stopped_at is None

    # Locking again does nothing, select still ends the recording
    ui.press(Button.UP)
    assert session.stopped_at is None
    ui.press(Button.SELECT)
    voice.wait_stopped(session)
    voice.send_result(session, ["hello"])


def test_locked_recording_has_the_same_limit(dut, ui, voice, session):
    started = session.frames[0][0]
    ui.press(Button.UP)
    speak(dut)
    voice.wait_stopped(session, timeout=RECORDING_LIMIT_S + 5)
    assert session.stopped_at - started == pytest.approx(RECORDING_LIMIT_S, abs=1.5)


@pytest.mark.requires_config("CONFIG_SERVICE_TOUCH")
def test_tap(ui, voice, session):
    width, height = ui.screenshot().size
    ui.tap(width // 2, height // 2)
    time.sleep(1.0)
    assert session.stopped_at is None

    before = ui.screenshot()
    # Just under the middle of the lock, which is lower on a round display
    ui.tap(width - 20, 96 if width == height else 62)
    time.sleep(0.5)
    assert ui.screenshot().tobytes() != before.tobytes()
    assert session.stopped_at is None

    ui.tap(width - 20, height // 2)
    voice.wait_stopped(session)
