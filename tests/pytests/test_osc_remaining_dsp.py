"""Remaining OSC processors: independent wire checks, numerical smoothing and host lifetimes."""
import gc
import socket
import struct

import pytest
import pyo
from pyo.lib import _core as native

pytestmark = pytest.mark.skipif(not pyo.withOSC(), reason='OSC unavailable in this build')


def osc_string(value):
    data = value.encode('utf8') + b'\0'
    return data + b'\0' * (-len(data) % 4)


def packet(path, types, values):
    data = bytearray(osc_string(path) + osc_string(',' + types))
    for kind, value in zip(types, values):
        if kind == 's':
            data.extend(osc_string(value))
        elif kind == 'b':
            data.extend(struct.pack('>i', len(value)))
            data.extend(value)
            data.extend(b'\0' * (-len(value) % 4))
        elif kind == 'm':
            data.extend(bytes(value))
        elif kind == 'c':
            data.extend(struct.pack('>I', ord(value)))
        elif kind not in 'TFN':
            data.extend(struct.pack('>' + ('q' if kind == 'h' else kind), value))
    return bytes(data)


def wire_socket(host='127.0.0.1'):
    result = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    if hasattr(socket, 'SO_EXCLUSIVEADDRUSE'):
        # Windows otherwise permits liblo's reusable socket to bind this port too.
        result.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
    result.bind((host, 0))
    result.settimeout(.2)
    return result


def process(server, blocks=1):
    server.start()
    try:
        for _ in range(blocks):
            server.process()
    finally:
        server.stop()


@pytest.mark.parametrize('rate', [1, 2, 5])
def test_scalar_send_exact_blocks_float_tag_and_source_retention(audio_server, rate):
    with wire_socket() as wire:
        source = pyo.Sig(.123456789123)
        sender = native.OscSend_base(source[0], wire.getsockname()[1], '/value', '127.0.0.1')
        sender.play()
        sender.setBufferRate(rate)
        del source
        gc.collect()
        audio_server.start()
        try:
            for block in range(rate * 3):
                audio_server.process()
                if (block + 1) % rate == 0:
                    assert wire.recv(65536) == packet('/value', 'f', [.123456789123])
                else:
                    wire.setblocking(False)
                    with pytest.raises(BlockingIOError):
                        wire.recv(65536)
                    wire.settimeout(.2)
        finally:
            audio_server.stop()
        old = sender.input
        with pytest.raises((TypeError, AttributeError)):
            sender.input = object()
        assert sender.input is old
        with pytest.raises(TypeError):
            del sender.input


@pytest.mark.parametrize('types,values', [
    ('ihfdscTFN', [2**30, -(2**60), .25, .75, 'héllo', 'Z', 0, 0, 0]),
    ('b', [b'\x00\x7f\x80\xff']),
    ('b', [bytearray(b'ab\0c')]),
    ('b', [[chr(0), chr(127), chr(128), chr(255)]]),
    ('m', [[0, 144, 60, 100]]),
    ('', []),
])
def test_typed_sender_independent_wire_encoder(audio_server, types, values):
    with wire_socket() as wire:
        obj = native.OscDataSend_base(types, wire.getsockname()[1], '/typed', '127.0.0.1')
        obj.play()
        obj.send(values)
        process(audio_server)
        encoded_values = [bytes(ord(ch) for ch in values[0])] if types == 'b' and isinstance(values[0], list) else values
        assert wire.recv(65536) == packet('/typed', types, encoded_values)


def test_deferred_payload_mutation_lifo_stop_and_numeric_protocol(audio_server):
    with wire_socket() as wire:
        obj = native.OscDataSend_base('f', wire.getsockname()[1], '/live', '127.0.0.1')
        obj.play()
        conversions = []

        class Number:
            def __float__(self):
                conversions.append('converted')
                return .75

        first, second = [.1], [.2]
        obj.send(first)
        obj.send(second)
        obj.stop()
        first[0] = Number()
        second[0] = .5
        process(audio_server)
        assert not conversions
        obj.play()
        process(audio_server)
        assert wire.recv(65536) == packet('/live', 'f', [.5])
        assert wire.recv(65536) == packet('/live', 'f', [.75])
        assert conversions == ['converted']


@pytest.mark.parametrize('types,values', [
    ('i', [2**40]), ('h', [2**80]), ('ii', [1]), ('m', [[0, 1, 2]]),
    ('m', [[0, 1, 2, 256]]), ('b', [['too long']]), ('c', ['é']),
    ('s', ['nul\0text']), ('f', [object()]), ('i', [1.5]),
])
def test_invalid_payloads_leave_queue_and_registry_unchanged(audio_server, types, values):
    with wire_socket() as wire:
        obj = native.OscDataSend_base(types, wire.getsockname()[1], '/typed', '127.0.0.1')
        obj.play()
        count = audio_server.getNumberOfStreams()
        with pytest.raises((TypeError, ValueError, OverflowError)):
            obj.send(values)
        process(audio_server)
        wire.setblocking(False)
        with pytest.raises(BlockingIOError):
            wire.recv(65536)
        assert audio_server.getNumberOfStreams() == count


def test_mutated_payload_length_is_rejected_safely_at_dispatch(audio_server, capsys):
    with wire_socket() as wire:
        obj = native.OscDataSend_base('i', wire.getsockname()[1], '/live', '127.0.0.1')
        obj.play()
        payload = [1]
        obj.send(payload)
        payload.clear()
        process(audio_server)
        assert 'value count' in capsys.readouterr().err
        obj.send([2])
        process(audio_server)
        assert wire.recv(65536) == packet('/live', 'i', [2])


@pytest.mark.parametrize('types,values,expected', [
    ('ihfdscTFN', [123, 2**60, .25, .75, 'héllo', 'Z', 0, 0, 0],
     (123, 2**60, .25, .75, 'héllo', 'Z', True, False, None)),
    ('b', [b'\0\x80\xff'], (['\0', chr(128), chr(255)],)),
    ('m', [[0, 144, 60, 100]], ([0, 144, 60, 100],)),
    ('', [], ()),
])
def test_typed_receiver_independent_packets_and_owned_callback_values(audio_server, types, values, expected):
    events = []
    receiver = native.OscDataReceive_base(0, ['/data/*', '/data/value'], lambda *args: events.append(args))
    receiver.play()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        sender.sendto(packet('/data/value', types, values), ('127.0.0.1', receiver.getPort()))
    process(audio_server)
    assert events == [('/data/value',) + expected]
    gc.collect()
    assert events == [('/data/value',) + expected]


def test_pattern_list_mutation_callback_edits_errors_and_packet_order(audio_server, capsys):
    patterns = ['/first']
    events = []
    holder = {}

    def callback(path, value):
        events.append((path, value))
        if value == 1:
            patterns[:] = ['/second']
        elif value == 2:
            holder['receiver'].addAddress('/third')
            raise RuntimeError('isolated callback error')
        elif value == 3:
            with pytest.raises(RuntimeError):
                audio_server.process()
            holder.pop('receiver')
            gc.collect()

    holder['receiver'] = native.OscDataReceive_base(0, patterns, callback)
    holder['receiver'].play()
    port = holder['receiver'].getPort()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        for path, value in [('/first', 1), ('/second', 2), ('/third', 3)]:
            sender.sendto(packet(path, 'i', [value]), ('127.0.0.1', port))
    process(audio_server)
    assert events == [('/first', 1), ('/second', 2), ('/third', 3)]
    assert 'isolated callback error' in capsys.readouterr().err


@pytest.mark.parametrize('num', [1, 3, 8])
def test_vector_order_smoothing_type_filter_and_deleted_view(audio_server, num):
    receiver = pyo.OscListReceive(0, ['/a', '/b'], num=num, mul=[1, .5], add=[0, .1])
    port = receiver._mainReceiver.getPort()
    views = receiver['/a']
    target = pyo.DataTable(audio_server.getBufferSize())
    recorder = pyo.TableRec(pyo.Dummy([views[0]]), target, fadetime=0).play()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        sender.sendto(packet('/a', 'd' * num, [.9] * num), ('127.0.0.1', port))
    process(audio_server)
    assert receiver.get('/a') == [0] * num
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        sender.sendto(packet('/a', 'f' * num + 's', [.25] * num + ['extra']), ('127.0.0.1', port))
    recorder.play()
    process(audio_server)
    value = 0
    factor = struct.unpack('f', struct.pack('f', 1 / (.01 * audio_server.getSamplingRate())))[0]
    expected = []
    for _ in range(audio_server.getBufferSize()):
        value = struct.unpack('f', struct.pack('f', value + (.25 - value) * factor))[0]
        expected.append(value)
    assert target.getTable() == pytest.approx(expected, abs=2e-7)
    assert len(receiver['/a']) == num and len(receiver.getBaseObjects()) == 2 * num
    receiver.setInterpolation(False)
    receiver.setValue('/a', [.4] * num)
    process(audio_server)
    assert receiver.get('/a') == pytest.approx([.4] * num)
    receiver.delAddress('/a')
    process(audio_server)
    assert views[0]._getStream().getValue() == 0


@pytest.mark.parametrize('num', [0, -1, 2**80])
def test_vector_invalid_sizes_and_indices(audio_server, num):
    count = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, OverflowError)):
        pyo.OscListReceive(0, '/a', num=num)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('order', [-1, 3, 2**80])
def test_vector_typed_views_and_rejected_updates(audio_server, order):
    producer = native.OscListReceiver_base(0, ['/a'], 3)
    with pytest.raises((ValueError, OverflowError)):
        native.OscListReceive_base(producer, '/a', order)
    with pytest.raises(TypeError):
        native.OscListReceive_base(pyo.Sig(.3)[0], '/a', 0)
    producer.setValue('/a', [.1, .2, .3])
    with pytest.raises((TypeError, ValueError)):
        producer.setValue('/a', [1, object(), 3])
    view = native.OscListReceive_base(producer, '/a', 1)
    view.play()
    view.setInterpolation(0)
    del producer
    gc.collect()
    process(audio_server)
    assert view._getStream().getValue() == pytest.approx(.2)


@pytest.mark.parametrize('family', ['send', 'data_send', 'data_receive', 'list'])
def test_cycles_and_detached_streams(audio_server, family):
    before = audio_server.getNumberOfStreams()
    if family == 'send':
        source = pyo.Sig(.3)
        obj = native.OscSend_base(source[0], 12345, '/a')
        obj.play()
        source._cycle = obj
        stream = obj._getStream()
        del obj, source
    elif family == 'data_send':
        obj = native.OscDataSend_base('N', 12345, '/a')
        obj.play()
        payload = [obj]
        obj.send(payload)
        stream = obj._getStream()
        del obj, payload
    elif family == 'data_receive':
        class Callback:
            def __call__(self, *args):
                return None
        callback = Callback()
        obj = native.OscDataReceive_base(0, ['/a'], callback)
        obj.play()
        callback.owner = obj
        stream = obj._getStream()
        del obj, callback
    else:
        producer = native.OscListReceiver_base(0, ['/a'], 3)
        obj = native.OscListReceive_base(producer, '/a', 1)
        obj.play()
        obj.mul = obj
        stream = obj._getStream()
        del obj, producer
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    assert not stream.isPlaying()


@pytest.mark.parametrize('port', [-1, 65536, 2**80])
def test_invalid_network_configuration_leaves_no_streams(audio_server, port):
    source = pyo.Sig(.3)
    count = audio_server.getNumberOfStreams()
    constructors = [lambda: native.OscSend_base(source[0], port, '/a'),
                    lambda: native.OscDataSend_base('i', port, '/a'),
                    lambda: native.OscDataReceive_base(port, ['/a'], lambda *args: None),
                    lambda: native.OscListReceiver_base(port, ['/a'], 3)]
    for construct in constructors:
        with pytest.raises((ValueError, OverflowError)):
            construct()
        gc.collect()
        assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('factor', [2, -2])
def test_resampling_configuration_and_delayed_send(audio_server, factor):
    with wire_socket() as wire:
        audio_server.beginResamplingBlock(factor)
        source = pyo.Sig(.3)
        sender = native.OscSend_base(source[0], wire.getsockname()[1], '/a')
        sender.play()
        producer = native.OscListReceiver_base(0, ['/a'], 3)
        view = native.OscListReceive_base(producer, '/a', 2)
        view.play()
        producer.setValue('/a', [.1, .2, .3])
        view.setInterpolation(0)
        audio_server.endResamplingBlock()
        with pytest.raises(ValueError):
            native.OscListReceive_base(producer, '/a', 1)
        process(audio_server)
        assert wire.recv(65536) == packet('/a', 'f', [.3])
        assert view._getStream().getValue() == pytest.approx(.3)


def test_malformed_packets_are_bounded_and_callbacks_keep_working(audio_server):
    events = []
    receiver = native.OscDataReceive_base(0, ['/a'], lambda *args: events.append(args))
    receiver.play()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        for malformed in [b'bad', b'/a\0\0,i\0\0', b'#bundle\0' + b'\0' * 8 + b'\xff' * 4]:
            sender.sendto(malformed, ('127.0.0.1', receiver.getPort()))
    process(audio_server, 4)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        sender.sendto(packet('/a', 'i', [123]), ('127.0.0.1', receiver.getPort()))
    process(audio_server)
    assert events == [('/a', 123)]


def test_base_objects_wait_for_play_and_facades_activate(audio_server):
    source = pyo.Sig(.3)
    with wire_socket() as wire:
        port = wire.getsockname()[1]
        objects = [native.OscSend_base(source[0], port, '/a'),
                   native.OscDataSend_base('i', port, '/a'),
                   native.OscDataReceive_base(0, ['/a'], lambda *args: None)]
        producer = native.OscListReceiver_base(0, ['/a'], 2)
        view = native.OscListReceive_base(producer, '/a', 0)
        assert all(not obj._getStream().isPlaying() for obj in objects + [producer, view])
        facade = pyo.OscSend(source, port, ['/a', '/b'])
        assert all(obj._getStream().isPlaying() for obj in facade.getBaseObjects())
        process(audio_server)
        assert {wire.recv(65536), wire.recv(65536)} == {packet('/a', 'f', [.3]), packet('/b', 'f', [.3])}
        replacement = pyo.Sig(.7)
        facade.setInput(replacement, fadetime=0)
        del replacement
        gc.collect()
        process(audio_server, 2)
        received = [wire.recv(65536) for _ in range(4)]
        assert set(received[-2:]) == {packet('/a', 'f', [.7]), packet('/b', 'f', [.7])}


def test_facade_typed_routing_and_broadcast(audio_server):
    with wire_socket() as wire:
        obj = pyo.OscDataSend('i', wire.getsockname()[1], ['/a', '/b'])
        obj.send([1], '/a')
        obj.send([2])
        process(audio_server)
        assert [wire.recv(65536) for _ in range(3)] == [packet('/a', 'i', [2]),
                                                                     packet('/a', 'i', [1]),
                                                                     packet('/b', 'i', [2])]


def test_payload_conversion_reentry_keeps_snapshots_alive(audio_server):
    with wire_socket() as wire:
        obj = native.OscDataSend_base('fb', wire.getsockname()[1], '/safe')
        obj.play()
        payload = []

        class Number:
            def __float__(self):
                payload.clear()
                gc.collect()
                return .25

        payload[:] = [Number(), bytearray(b'copied')]
        obj.send(payload)
        process(audio_server)
        assert wire.recv(65536) == packet('/safe', 'fb', [.25, b'copied'])


def test_busy_ports_fail_without_registering_resources(audio_server):
    # Match liblo's wildcard listener so Windows rejects the overlapping bind.
    with wire_socket('0.0.0.0') as occupied:
        port = occupied.getsockname()[1]
        count = audio_server.getNumberOfStreams()
        for constructor in [lambda: native.OscDataReceive_base(port, ['/a'], lambda *args: None),
                            lambda: native.OscListReceiver_base(port, ['/a'], 3)]:
            with pytest.raises(OSError):
                constructor()
            gc.collect()
            assert audio_server.getNumberOfStreams() == count


def test_typed_receiver_facade_edits_shared_patterns_once(audio_server):
    events = []
    obj = pyo.OscDataReceive(0, ['/first'], lambda *args: events.append(args))
    obj.addAddress('/second')
    assert obj.getAddresses() == ['/first', '/second']
    obj.delAddress('/first')
    assert obj.getAddresses() == ['/second']
    port = obj.getBaseObjects()[0].getPort()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        sender.sendto(packet('/first', 'i', [1]), ('127.0.0.1', port))
        sender.sendto(packet('/second', 'i', [2]), ('127.0.0.1', port))
    process(audio_server)
    assert events == [('/second', 2)]
