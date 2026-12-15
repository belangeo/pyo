"""Connect native Python MIDI clients only to ports owned by an isolated ALSA fixture."""
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time
import weakref

from portaudio_test_server import portaudio_server


def wait_for(condition):
    deadline = time.monotonic() + 8
    while not condition():
        assert time.monotonic() < deadline, "PortMidi loopback timed out"
        time.sleep(0.001)


fixture_path = os.environ["ASIG_PORTMIDI_FIXTURE"]
fixture = subprocess.Popen([fixture_path, "--fixture"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
listener = dispatcher = server = None
second_fixture = None
try:
    description = fixture.stdout.readline().strip()
    if not description:
        _, errors = fixture.communicate(timeout=5)
        if fixture.returncode == 77:
            print(errors)
            raise SystemExit(77)
        raise AssertionError(errors)
    source_name, sink_name = description.split()
    second_fixture = subprocess.Popen(
        [fixture_path, "--fixture"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
    )
    second_description = second_fixture.stdout.readline().strip()
    assert second_description, "Could not create the server's private MIDI fixture"
    server_source_name, server_sink_name = second_description.split()
    pyo = importlib.import_module(sys.argv[1])
    native = importlib.import_module("pyo.lib._core")
    assert pyo.withPortmidi()
    input_names, input_ids = pyo.pm_get_input_devices()
    output_names, output_ids = pyo.pm_get_output_devices()
    input_id = next(device for name, device in zip(input_names, input_ids) if source_name in name)
    output_id = next(device for name, device in zip(output_names, output_ids) if sink_name in name)
    server_input_id = next(device for name, device in zip(input_names, input_ids) if server_source_name in name)
    server_output_id = next(device for name, device in zip(output_names, output_ids) if server_sink_name in name)
    events = []
    def receive(status, data1, data2, device):
        events.append((status, data1, data2, device))
        if status == 0x91:
            listener.stop()
    listener = native.MidiListener_base(receive, [input_id], 1)
    dispatcher = native.MidiDispatcher_base([output_id])
    listener.play()
    dispatcher.play()
    assert listener.getDeviceInfos() and dispatcher.getDeviceInfos()
    dispatcher.send(0xB0, 7, 96, 5, output_id)
    wait_for(lambda: (0xB0, 7, 96, input_id) in events)
    dispatcher.sendx(bytes([0xF0, 0x7D, 1, 0xF7]), 10, output_id)
    wait_for(lambda: (0xF0, 0x7D, 1, input_id) in events)
    assert pyo.pm_count_devices() >= 2
    dispatcher.send(0x91, 60, 80, 5, output_id)
    wait_for(lambda: any(event[0] == 0x91 for event in events))
    listener.stop()
    # The dispatcher lease survives listener cleanup, and the listener can reopen its input.
    listener.play()
    dispatcher.send(0xB0, 7, 64, 5, output_id)
    wait_for(lambda: (0xB0, 7, 64, input_id) in events)

    listener.stop()
    # Dropping the final Python owner from a MIDI callback must defer native thread cleanup safely.
    owners = []
    class ReleasingListener(native.MidiListener_base):
        pass
    def release_owner(*event):
        owners.clear()
    owners.append(ReleasingListener(release_owner, [input_id], 0))
    reference = weakref.ref(owners[0])
    owners[0].play()
    dispatcher.send(0xB1, 7, 1, 5, output_id)
    wait_for(lambda: reference() is None)
    listener.play()

    if pyo.withPortaudio():
        with portaudio_server() as (_, environment):
            os.environ.update(environment)
            os.environ["PYO_SERVER_AUDIO"] = "portaudio"
            os.environ["PYO_SERVER_MIDI"] = "portmidi"
            # A failed audio boot must not open or leak the MIDI ports needed by the next Server.
            failed = pyo.Server(sr=48000, buffersize=128, duplex=0, verbosity=0)
            failed.setOutputDevice(1 << 30)
            failed.setMidiInputDevice(server_input_id)
            failed.setMidiOutputDevice(server_output_id)
            failed.boot()
            assert not failed.getIsBooted()
            server = pyo.Server(sr=48000, buffersize=128, duplex=0, verbosity=0)
            server.setMidiInputDevice(server_input_id)
            server.setMidiOutputDevice(server_output_id)
            server.boot()
            assert server.getIsBooted()
            controller = pyo.Midictl(ctlnumber=7, minscale=0, maxscale=1, init=0)
            server.start()
            server.ctlout(7, 96, 1)
            wait_for(lambda: abs(controller.get() - 96 / 127) < 0.001)
            listener.stop()
            dispatcher.stop()
            server.ctlout(7, 32, 1)
            wait_for(lambda: abs(controller.get() - 32 / 127) < 0.001)
            server.stop()
            server.shutdown()
            server = None
    print(f"{sys.argv[1]} native MIDI listener, dispatcher, server, SysEx, and shared leases passed.")
finally:
    if server is not None and server.getIsBooted():
        server.stop()
        server.shutdown()
    if listener is not None:
        listener.stop()
    if dispatcher is not None:
        dispatcher.stop()
    if fixture.poll() is None:
        fixture.terminate()
    fixture.communicate(timeout=5)
    if second_fixture is not None:
        if second_fixture.poll() is None:
            second_fixture.terminate()
        second_fixture.communicate(timeout=5)
