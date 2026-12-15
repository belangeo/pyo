"""Use an owned dummy server to exercise transport, dimension changes, and remote shutdown."""
import ctypes
import ctypes.util
import importlib
import os
import shutil
import subprocess
import sys
import tempfile
import time

server_name = f"asig_lifecycle_{os.getpid()}"
os.environ["JACK_DEFAULT_SERVER"] = server_name
jack = ctypes.CDLL(ctypes.util.find_library("jack"))
jack.jack_client_open.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.POINTER(ctypes.c_uint)]
jack.jack_client_open.restype = ctypes.c_void_p
for name in ("jack_transport_start", "jack_transport_stop", "jack_client_close"):
    getattr(jack, name).argtypes = [ctypes.c_void_p]
jack.jack_set_buffer_size.argtypes = [ctypes.c_void_p, ctypes.c_uint]


def wait_for(condition):
    deadline = time.monotonic() + 5
    while not condition():
        assert time.monotonic() < deadline, "JACK lifecycle operation timed out"
        time.sleep(0.01)


with tempfile.TemporaryFile() as log:
    process = subprocess.Popen(
        [shutil.which("jackd"), "--no-realtime", "--name", server_name,
         "-d", "dummy", "-r", "48000", "-p", "128"], stdout=log, stderr=log,
    )
    probe = None
    server = None
    try:
        status = ctypes.c_uint()
        deadline = time.monotonic() + 5
        while probe is None:
            assert process.poll() is None, "Dummy JACK server exited during startup"
            probe = jack.jack_client_open(b"asig_lifecycle_probe", 1, ctypes.byref(status))
            assert time.monotonic() < deadline, "Could not connect to owned dummy server"
            time.sleep(0.05)
        pyo = importlib.import_module(sys.argv[1])
        server = pyo.Server(audio="jack", midi="jack", duplex=0, verbosity=0)
        server.setJackAuto(False, False)
        server.setIsJackTransportSlave(True)
        server.boot()
        assert server.getIsBooted()
        oscillator = pyo.Sine(440, mul=0.1).out()
        jack.jack_transport_start(probe)
        wait_for(lambda: server.getIsStarted() and server.getCurrentTimeInSamples() > 0)
        jack.jack_transport_stop(probe)
        wait_for(lambda: not server.getIsStarted())
        jack.jack_transport_start(probe)
        wait_for(server.getIsStarted)
        assert jack.jack_set_buffer_size(probe, server.getBufferSize() * 2) == 0
        wait_for(lambda: not server.getIsBooted())

        # Reopen at the new negotiated size, then terminate only this test's JACK server.
        server.setIsJackTransportSlave(False)
        server.boot()
        assert server.getIsBooted()
        oscillator = pyo.Sine(440, mul=0.1).out()
        server.start()
        wait_for(lambda: server.getCurrentTimeInSamples() > 0)
        process.terminate()
        process.wait(timeout=5)
        wait_for(lambda: not server.getIsBooted())
        assert not server.getIsStarted()
    finally:
        if server is not None and server.getIsBooted():
            server.shutdown()
        if probe:
            jack.jack_client_close(probe)
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)
print("JACK transport, dimension-change cleanup, and remote shutdown passed.")
