"""Opt-in PulseAudio tests; each integration scenario owns a private null-sink daemon."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


@pytest.mark.skipif(os.environ.get("ASIG_TEST_PULSEAUDIO") != "1", reason="opt-in PulseAudio integration")
@pytest.mark.parametrize("module", ["pyo", "pyo64"])
def test_pulse_backend(module):
    if not shutil.which("pulseaudio") or not shutil.which("pactl"):
        pytest.skip("PulseAudio daemon and pactl are required")
    package_root = os.environ.get("PYO_TEST_PACKAGE_ROOT", str(Path(__file__).resolve().parents[2]))
    environment = dict(os.environ, PYTHONPATH=package_root + os.pathsep + os.environ.get("PYTHONPATH", ""))
    result = subprocess.run(
        [sys.executable, str(Path(__file__).with_name("pulse_scenario.py")), module],
        capture_output=True, text=True, timeout=30, env=environment,
    )
    if module == "pyo64" and "No module named 'pyo._pyo64'" in result.stderr:
        pytest.skip("double precision extension is not installed")
    assert result.returncode == 0, result.stdout + result.stderr


def test_pulse_without_backend(capfd, monkeypatch):
    import pyo

    if pyo.withPulseAudio():
        pytest.skip("this build includes PulseAudio")
    monkeypatch.delenv("PYO_SERVER_AUDIO", raising=False)
    server = pyo.Server(audio="pulseaudio", verbosity=1).boot()
    assert not server.getIsBooted()
    assert "built without PulseAudio support" in capfd.readouterr().out
