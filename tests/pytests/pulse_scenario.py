"""Validate a pyo precision against a private PulseAudio null sink."""
import array
import importlib
import os
from pathlib import Path
import sys
import tempfile
import time
import wave

from pulse_test_server import pulse_server


def wait_for(condition):
    deadline = time.monotonic() + 5
    while not condition():
        assert time.monotonic() < deadline, "PulseAudio processing did not advance"
        time.sleep(0.01)


with pulse_server() as (process, environment):
    os.environ.update(environment)
    pyo = importlib.import_module(sys.argv[1])
    assert pyo.withPulseAudio()
    server = pyo.Server(sr=44100, buffersize=127, nchnls=2, ichnls=2,
                        audio="pulseaudio", duplex=1, verbosity=0).boot()
    assert server.getIsBooted()
    assert server.getSamplingRate() == 44100 and server.getBufferSize() == 127
    sine = pyo.Sine(440, mul=0.1).out(1)
    captured = pyo.Input(chnl=1).out(0)
    with tempfile.TemporaryDirectory(prefix="asig-pulse-recording-") as directory:
        path = Path(directory) / "recording.wav"
        server.recordOptions(filename=str(path), fileformat=0, sampletype=0)
        server.recstart()
        server.start()
        wait_for(lambda: server.getCurrentTimeInSamples() > 44100 * 0.5 and abs(captured.get()) > 0.01)
        server.stop()
        elapsed = server.getCurrentTimeInSamples()
        time.sleep(0.05)
        assert server.getCurrentTimeInSamples() == elapsed
        server.recstop()
        with wave.open(str(path), "rb") as recording:
            assert recording.getnchannels() == 2 and recording.getframerate() == 44100
            samples = array.array("h", recording.readframes(recording.getnframes()))
        if sys.byteorder == "big":
            samples.byteswap()
        assert max(map(abs, samples[1::2])) > 2000
        assert max(map(abs, samples[::2])) > 1000, "PulseAudio capture was silent"
        server.start()
        wait_for(lambda: server.getCurrentTimeInSamples() > elapsed + 1000)
        server.stop()
        server.shutdown()
    assert not server.getIsBooted()
    server.boot()
    assert server.getIsBooted()
    sine = pyo.Sine(440, mul=0.1).out()
    server.start()
    wait_for(lambda: server.getCurrentTimeInSamples() > 1000)
    process.terminate()
    process.wait(timeout=5)
    wait_for(lambda: not server.getIsBooted())
    assert not server.getIsStarted()

    # A failed reconnect leaves cleanup safe and allows a later boot attempt.
    server.boot()
    assert not server.getIsBooted()
print(f"{sys.argv[1]} PulseAudio playback/capture, recording, lifecycle, and remote shutdown passed.")
