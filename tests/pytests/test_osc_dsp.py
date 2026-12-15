"""Optional OSC receiver behavior, UDP integration, validation and ownership."""
import gc
import socket
import struct

import pytest
import pyo
from pyo.lib import _core as native

pytestmark = pytest.mark.skipif(not pyo.withOSC(), reason='OSC is unavailable in this build')


def packet(path, value, kind='f'):
    def string(text):
        data = text.encode('utf8') + b'\0'
        return data + b'\0' * (-len(data) % 4)
    return string(path) + string(',' + kind) + (string(value) if kind == 's' else struct.pack('>' + kind, value))


@pytest.mark.parametrize('kind,value', [('f', .75), ('d', .3125), ('i', 3)])
def test_udp_messages_fill_same_block(audio_server, kind, value):
    receiver = pyo.OscReceive(0, ['/control', '/other'])
    receiver.setInterpolation(False)
    frames = audio_server.getBufferSize()
    table = pyo.DataTable(frames)
    rec = pyo.TableRec(pyo.Dummy([receiver['/control']]), table, fadetime=0).play()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        sender.sendto(packet('/control', value, kind), ('127.0.0.1', receiver._mainReceiver.getPort()))
    audio_server.start()
    audio_server.process()
    assert table.getTable() == [value] * frames
    assert receiver.get('/other') == 0


def test_unknown_paths_and_wrong_types(audio_server):
    receiver = pyo.OscReceive(0, '/control')
    receiver.setInterpolation(False)
    receiver.setValue('/control', .5)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        address = ('127.0.0.1', receiver._mainReceiver.getPort())
        sender.sendto(packet('/unknown', .25), address)
        sender.sendto(packet('/control', 'ignored', 's'), address)
    audio_server.start()
    audio_server.process()
    assert receiver.get('/control') == .5
    view = native.OscReceive_base(receiver._mainReceiver, '/unknown')
    view.setInterpolation(0)
    audio_server.process()
    assert view._getStream().getValue() == .25
    receiver._mainReceiver.delAddress('/unknown')
    audio_server.process()
    assert view._getStream().getValue() == 0


@pytest.mark.parametrize('path', [None, 1, '', 'bad', '/nul\0path'])
def test_invalid_paths_do_not_register_streams(audio_server, path):
    count = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, TypeError)):
        native.OscReceiver_base(0, [path])
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('port', [-1, 65536, 2**40])
def test_invalid_ports(audio_server, port):
    with pytest.raises((ValueError, OverflowError)):
        native.OscReceiver_base(port, ['/a'])


def test_output_type_and_snapshot_validation(audio_server):
    source = pyo.Sig(1)
    with pytest.raises(TypeError):
        native.OscReceive_base(source[0], '/a')
    audio_server.beginResamplingBlock(-2)
    producer = native.OscReceiver_base(0, ['/a'])
    audio_server.endResamplingBlock()
    with pytest.raises(ValueError):
        native.OscReceive_base(producer, '/a')


def test_dynamic_addresses_and_retained_view(audio_server):
    receiver = pyo.OscReceive(0, '/a')
    receiver.addAddress(['/b', '/c'])
    assert receiver.getAddresses() == ['/a', '/b', '/c']
    receiver.setInterpolation(False)
    receiver.setValue(['/a', '/b', '/c'], [.1, .2, .3])
    view = receiver['/b']
    receiver.delAddress('/b')
    assert receiver.getAddresses() == ['/a', '/c']
    audio_server.start()
    audio_server.process()
    assert view._getStream().getValue() == 0
    receiver.addAddress('/b')
    receiver.setInterpolation(False)
    receiver.setValue('/b', .75)
    audio_server.process()
    assert view._getStream().getValue() == .75
    del receiver
    gc.collect()
    audio_server.process()
    assert view._getStream().getValue() == .75
    del view
    gc.collect()
    assert audio_server.getNumberOfStreams() == 0


def test_released_socket_can_be_bound_again(audio_server):
    receiver = pyo.OscReceive(0, '/a')
    port = receiver._mainReceiver.getPort()
    del receiver
    gc.collect()
    other = pyo.OscReceive(port, '/a')
    assert other._mainReceiver.getPort() == port
