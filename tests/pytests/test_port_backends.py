"""Optional integration tests for the shared PortAudio/PortMidi backends."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


@pytest.mark.parametrize("module", ["pyo", "pyo64"])
@pytest.mark.parametrize("backend", ["portaudio", "portmidi"])
def test_native_port_backend(module, backend):
    if os.environ.get(f"ASIG_TEST_{backend.upper()}") != "1":
        pytest.skip(f"opt-in {backend} integration")
    if not shutil.which("pulseaudio") or not shutil.which("pactl"):
        pytest.skip("private PulseAudio null-sink tools are required")
    if backend == "portmidi" and not os.environ.get("ASIG_PORTMIDI_FIXTURE"):
        pytest.skip("ASIG_PORTMIDI_FIXTURE must identify the private ALSA loopback executable")
    root = os.environ.get("PYO_TEST_PACKAGE_ROOT", str(Path(__file__).resolve().parents[2]))
    environment = dict(os.environ, PYTHONPATH=root + os.pathsep + os.environ.get("PYTHONPATH", ""))
    result = subprocess.run(
        [sys.executable, str(Path(__file__).with_name(f"{backend}_scenario.py")), module],
        env=environment, capture_output=True, text=True, timeout=40,
    )
    if result.returncode == 77:
        pytest.skip("ALSA sequencer is unavailable")
    if module == "pyo64" and "No module named 'pyo._pyo64'" in result.stderr:
        pytest.skip("double precision extension is not installed")
    assert result.returncode == 0, result.stdout + result.stderr


def test_windows_manual_server_without_portaudio(monkeypatch):
    import importlib
    from types import SimpleNamespace

    server_module = importlib.import_module("pyo.lib.server")
    monkeypatch.setattr(server_module, "sys", SimpleNamespace(platform="win32"))
    monkeypatch.setattr(server_module, "withPortaudio", lambda: False)
    def unexpected_query(host):
        raise AssertionError("Manual rendering must not query unavailable PortAudio devices")
    monkeypatch.setattr(server_module, "pa_get_default_devices_from_host", unexpected_query)
    server = server_module.Server(audio="manual", verbosity=0).boot()
    try:
        assert server.getIsBooted()
    finally:
        server.shutdown()
    server.reinit(audio="manual")
    server.boot()
    try:
        assert server.getIsBooted()
    finally:
        server.shutdown()
