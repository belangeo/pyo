"""ASIO configuration and discovery contracts without loading a physical driver."""

import pytest
import pyo
from pyo.lib import _core, server as server_module


def test_asio_host_selection_is_strict(monkeypatch):
    monkeypatch.setattr(_core, "withPortaudioAsio", lambda: False)
    with pytest.raises(RuntimeError, match="lacks ASIO"):
        _core.pa_get_default_devices_from_host("asio")
    monkeypatch.setattr(_core, "withPortaudioAsio", lambda: True)
    monkeypatch.setattr(_core, "pa_get_host_apis", lambda: [
        {"type": 13, "name": "Windows WASAPI", "default_input": 7, "default_output": 8},
    ])
    with pytest.raises(RuntimeError, match="No ASIO driver"):
        _core.pa_get_default_devices_from_host("asio")
    monkeypatch.setattr(_core, "pa_get_host_apis", lambda: [
        {"type": 3, "name": "ASIO", "default_input": 3, "default_output": 3},
    ])
    assert _core.pa_get_default_devices_from_host(" ASIO ") == (3, 3)


def test_native_asio_does_not_query_portaudio(monkeypatch):
    monkeypatch.delenv("PYO_SERVER_AUDIO", raising=False)

    def unexpected_query(host):
        raise AssertionError("Native ASIO does not use PortAudio discovery")

    monkeypatch.setattr(server_module, "pa_get_default_devices_from_host", unexpected_query)
    server = pyo.Server(audio="asio", nchnls=2, ichnls=2, verbosity=0)
    assert server.setAsioOptions(input_channels=[7, 3], output_channels=[5, 2]) is server
    server.reinit(audio="manual")
    server.boot()
    with pytest.raises(RuntimeError, match="before booting"):
        server.setAsioOptions()
    server.shutdown()


@pytest.mark.parametrize("options,error", [
    ({"driver": ""}, ValueError),
    ({"driver": "driver\0suffix"}, ValueError),
    ({"driver": 3}, ValueError),
    ({"output_channels": [0]}, ValueError),
    ({"output_channels": [0, 0]}, ValueError),
    ({"output_channels": [-1, 1]}, ValueError),
    ({"output_channels": [0, 2**80]}, OverflowError),
    ({"input_channels": [0, .5]}, TypeError),
])
def test_invalid_asio_options(options, error):
    server = pyo.Server(audio="manual", nchnls=2, ichnls=2, verbosity=0)
    with pytest.raises(error):
        server.setAsioOptions(**options)


def test_asio_queries_without_boot():
    server = pyo.Server(audio="manual", verbosity=0)
    with pytest.raises(RuntimeError):
        server.getAsioInfo()
    with pytest.raises(RuntimeError):
        server.asioControlPanel()
    if pyo.withAsio():
        for driver in pyo.asio_get_devices():
            assert isinstance(driver["id"], str) and driver["id"]
            assert isinstance(driver["name"], str)
    else:
        with pytest.raises(RuntimeError, match="without native ASIO"):
            pyo.asio_get_devices()


def test_unregistered_native_driver_can_recover(monkeypatch):
    monkeypatch.delenv("PYO_SERVER_AUDIO", raising=False)
    server = pyo.Server(audio="asio", duplex=0, verbosity=0)
    server.setAsioOptions(driver="{00000000-0000-0000-0000-000000000001}")
    server.boot()
    assert not server.getIsBooted()
    server.reinit(audio="manual")
    server.boot()
    assert server.getIsBooted()
    server.shutdown()


def test_portaudio_structured_hosts():
    if not pyo.withPortaudio():
        with pytest.raises(RuntimeError, match="without PortAudio"):
            pyo.pa_get_host_apis()
        return
    for host in pyo.pa_get_host_apis():
        assert set(host) == {"index", "type", "name", "device_count", "default_input", "default_output"}
        assert isinstance(host["name"], str)
    with pytest.raises(ValueError):
        pyo.pa_asio_get_info(-1)
