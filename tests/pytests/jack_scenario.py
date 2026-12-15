"""Run against an isolated JACK dummy server, once per extension precision."""
import array
import importlib
import json
import math
import os
from pathlib import Path
import sys
import tempfile
import time
import wave

pyo = importlib.import_module(sys.argv[1])
name = f"asig_pyo_{os.getpid()}"
server = pyo.Server(sr=44100, buffersize=64, nchnls=2, ichnls=2,
                    duplex=1, audio="jack", midi="jack", jackname=name, verbosity=0)
server.setJackAuto(False, False)
server.setJackAutoConnectMidiInputPort([f"{name}:output"])
server.boot()
assert server.getIsBooted()
server.setJackInputPortNames("capture")
server.setJackOutputPortNames(["left", "right"])
server.setJackMidiInputPortName("midi_in")
server.setJackMidiOutputPortName("midi_out")
oscillator = pyo.Sine(freq=440, mul=0.1).out(0)
controller = pyo.Midictl(ctlnumber=7, minscale=0, maxscale=1, init=0)

with tempfile.TemporaryDirectory(prefix="asig-jack-") as directory:
    path = Path(directory) / "recording.wav"
    server.recordOptions(filename=str(path), fileformat=0, sampletype=0)
    server.recstart()
    server.start()
    server.ctlout(7, 96, 1)
    deadline = time.monotonic() + 5
    while (server.getCurrentTimeInSamples() < server.getSamplingRate() * 0.1 or
           not math.isclose(controller.get(), 96 / 127, abs_tol=0.001)):
        assert time.monotonic() < deadline, "JACK audio/MIDI did not advance"
        time.sleep(0.01)
    server.stop()
    # Let the last callback finish before closing the recording file.
    time.sleep(0.02)
    server.recstop()
    elapsed = server.getCurrentTimeInSamples()
    assert elapsed > 0
    with wave.open(str(path), "rb") as recording:
        assert recording.getnchannels() == 2
        assert recording.getframerate() == server.getSamplingRate()
        samples = array.array("h", recording.readframes(recording.getnframes()))
    if sys.byteorder == "big":
        samples.byteswap()
    left = samples[::2]
    right = samples[1::2]
    assert max(map(abs, left)) > 2000
    assert max(map(abs, right)) <= 1
    server.start()
    time.sleep(0.03)
    server.stop()
    assert server.getCurrentTimeInSamples() > elapsed
    server.shutdown()
    assert not server.getIsBooted()

# Boot/close the same server again to catch stale backend pointers and port registrations.
server.boot()
assert server.getIsBooted()
server.shutdown()
print(json.dumps({"precision": sys.argv[1], "rate": server.getSamplingRate(),
                  "frames": server.getBufferSize(), "elapsed": elapsed}))
