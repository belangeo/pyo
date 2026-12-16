"""Native WASAPI availability/configuration and opt-in physical endpoint lifecycle."""

import inspect
import os
from pathlib import Path
import subprocess
import sys

import pytest
import pyo
from pyo.lib import server as server_module


def test_platform_default_and_availability():
    expected = "pulseaudio" if sys.platform.startswith("linux") else (
        "wasapi" if sys.platform == "win32" else "portaudio"
    )
    assert inspect.signature(pyo.Server).parameters["audio"].default == expected
    assert inspect.signature(pyo.Server.reinit).parameters["audio"].default == expected
    if sys.platform != "win32":
        assert not pyo.withWasapi()


def test_native_wasapi_does_not_query_portaudio(monkeypatch):
    monkeypatch.delenv("PYO_SERVER_AUDIO", raising=False)

    def unexpected_query(host):
        raise AssertionError("Native WASAPI must not query PortAudio devices")

    monkeypatch.setattr(server_module, "pa_get_default_devices_from_host", unexpected_query)
    server = pyo.Server(audio="wasapi", duplex=0, verbosity=0)
    server.setWasapiOptions(exclusive=True, period=80, output_device="mock-endpoint")
    assert server._audio == "wasapi"
    server.reinit(audio="wasapi_exclusive", duplex=0)
    assert server._audio == "wasapi_exclusive"


@pytest.mark.parametrize("options,error", [
    ({"period": -1}, ValueError),
    ({"period": 2**40}, ValueError),
    ({"input_device": 3}, TypeError),
    ({"output_device": b"endpoint"}, TypeError),
    ({"output_device": ""}, ValueError),
    ({"input_device": "endpoint\0suffix"}, ValueError),
])
def test_invalid_wasapi_options(options, error):
    server = pyo.Server(audio="manual", verbosity=0)
    with pytest.raises(error):
        server.setWasapiOptions(**options)


def test_wasapi_options_require_inactive_configuration(audio_server):
    with pytest.raises(RuntimeError):
        audio_server.setWasapiOptions(period=64)
    with pytest.raises(RuntimeError):
        audio_server.getWasapiInfo()


def test_device_enumeration():
    if not pyo.withWasapi():
        with pytest.raises(RuntimeError, match="without native WASAPI"):
            pyo.wasapi_get_devices()
        return

    try:
        devices = pyo.wasapi_get_devices()
    except OSError:
        pytest.skip("Windows audio endpoint service is unavailable on this host")
    assert set(devices) == {"input", "output"}
    for direction in devices.values():
        for device in direction:
            assert isinstance(device["id"], str) and device["id"]
            assert isinstance(device["name"], str)
            assert isinstance(device["default"], bool)


@pytest.mark.parametrize("audio", ["wasapi", "wasapi_exclusive"])
def test_unavailable_wasapi_boot(audio, capfd, monkeypatch):
    monkeypatch.delenv("PYO_SERVER_AUDIO", raising=False)
    server = pyo.Server(audio=audio, duplex=0, verbosity=1)
    if pyo.withWasapi():
        server.setWasapiOptions(exclusive=audio.endswith("exclusive"), output_device="asig-missing-\u03b4-endpoint")
    server.boot()
    assert not server.getIsBooted()
    if not pyo.withWasapi():
        assert "without native WASAPI" in capfd.readouterr().out
    server.reinit(audio="manual")
    server.boot()
    assert server.getIsBooted()
    server.shutdown()


@pytest.mark.skipif(os.environ.get("ASIG_TEST_WASAPI") != "1", reason="opt-in Windows audio hardware")
@pytest.mark.parametrize("module", ["pyo", "pyo64"])
@pytest.mark.parametrize("exclusive", [False, True])
def test_physical_wasapi(module, exclusive):
    package_root = os.environ.get("PYO_TEST_PACKAGE_ROOT", str(Path(__file__).resolve().parents[2]))
    environment = dict(os.environ, PYTHONPATH=package_root + os.pathsep + os.environ.get("PYTHONPATH", ""))
    scenario = r'''
import importlib, sys, time
p = importlib.import_module(sys.argv[1])
assert p.withWasapi()
mode = "wasapi_exclusive" if sys.argv[2] == "True" else "wasapi"
s = p.Server(sr=48000, nchnls=2, buffersize=127, duplex=0, audio=mode, verbosity=1)
s.setWasapiOptions(period=0)
s.boot()
assert s.getIsBooted()
info = s.getWasapiInfo()
assert info["sample_rate"] == 48000 and info["buffer_frames"] > 0
assert info["mode"] == ("exclusive" if sys.argv[2] == "True" else "shared")
assert s.getBufferSize() == 127
blocks = [0]
def callback():
    blocks[0] += 1
    if blocks[0] == 1:
        try:
            s.shutdown()
        except RuntimeError:
            pass
        else:
            raise AssertionError("callback shutdown must be rejected")
    if blocks[0] == 8:
        s.stop()
s.setCallback(callback)
source = p.Sig(0).out()
s.start()
deadline = time.monotonic() + 5
while s.getIsStarted() and time.monotonic() < deadline:
    time.sleep(.01)
assert blocks[0] >= 8 and not s.getIsStarted()
s.start()
time.sleep(.05)
s.stop()
assert blocks[0] > 8
s.shutdown()
assert not s.getIsBooted()
'''
    result = subprocess.run(
        [sys.executable, "-c", scenario, module, str(exclusive)],
        env=environment, capture_output=True, text=True, timeout=20,
    )
    assert result.returncode == 0, result.stdout + result.stderr
