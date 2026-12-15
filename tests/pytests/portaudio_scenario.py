"""Exercise the shared PortAudio backend through a private ALSA/PulseAudio device."""
import array
import importlib
import os
from pathlib import Path
import sys
import tempfile
import time
import wave

from portaudio_test_server import portaudio_server


def wait_for(condition):
    deadline = time.monotonic() + 8
    while not condition():
        assert time.monotonic() < deadline, "PortAudio processing timed out"
        time.sleep(0.01)


with portaudio_server() as (_, environment):
    os.environ.update(environment)
    os.environ["PYO_SERVER_AUDIO"] = "portaudio"
    os.environ["PYO_SERVER_MIDI"] = "portmidi"
    pyo = importlib.import_module(sys.argv[1])
    assert pyo.withPortaudio()
    names, ids = pyo.pa_get_output_devices()
    assert names and ids
    assert pyo.pa_get_output_max_channels(ids[0]) >= 2
    server = pyo.Server(sr=48000, buffersize=127, nchnls=2, ichnls=2, duplex=1, verbosity=0).boot()
    assert server.getIsBooted()
    sine = pyo.Sine(440, mul=0.1).out(1)
    captured = pyo.Input(chnl=1).out(0)
    with tempfile.TemporaryDirectory(prefix="asig-portaudio-recording-") as directory:
        path = Path(directory) / "recording.wav"
        server.recordOptions(filename=str(path), fileformat=0, sampletype=0)
        server.recstart()
        server.start()
        wait_for(lambda: server.getCurrentTimeInSamples() > 24000 and abs(captured.get()) > 0.01)
        before_query = server.getCurrentTimeInSamples()
        # Queries borrow their own leases and must not terminate a running driver.
        inputs, outputs = pyo.pa_get_devices_infos()
        assert inputs and outputs
        assert pyo.pa_count_devices() > 0
        wait_for(lambda: server.getCurrentTimeInSamples() > before_query)
        server.stop()
        elapsed = server.getCurrentTimeInSamples()
        time.sleep(0.03)
        assert server.getCurrentTimeInSamples() == elapsed
        server.recstop()
        with wave.open(str(path), "rb") as recording:
            samples = array.array("h", recording.readframes(recording.getnframes()))
        if sys.byteorder == "big":
            samples.byteswap()
        assert max(map(abs, samples[1::2])) > 2000
        assert max(map(abs, samples[::2])) > 1000

        # Stopping from inside the render callback must request completion without self-joining.
        callbacks = []
        def stop_from_callback():
            callbacks.append(server.getCurrentTimeInSamples())
            if len(callbacks) == 5:
                server.stop()
        server.setCallback(stop_from_callback)
        server.start()
        wait_for(lambda: len(callbacks) >= 5 and not server.getIsStarted())
        assert len(callbacks) == 5
        server.shutdown()
    assert not server.getIsBooted()
    server.boot()
    assert server.getIsBooted()
    server.shutdown()
print(f"{sys.argv[1]} PortAudio capture, recording, queries, callback stop, and reboot passed.")
