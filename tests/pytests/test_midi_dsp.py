"""MIDI decoding, note allocation, gate envelopes, callbacks and source ownership."""
import gc

import pytest
import pyo


@pytest.mark.parametrize('constructor,args', [(pyo.Midictl_base, (7,)), (pyo.Bendin_base, ()),
                                              (pyo.Touchin_base, ()), (pyo.Programin_base, ())])
def test_controller_properties_and_arithmetic_cycles(audio_server, constructor, args):
    obj = constructor(*args)
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)
    for parameter in ('mul', 'add'):
        previous = getattr(obj, parameter)
        with pytest.raises((TypeError, AttributeError)):
            setattr(obj, parameter, object())
        assert getattr(obj, parameter) == previous
        with pytest.raises(TypeError):
            delattr(obj, parameter)
    for channel in (-1, 17, 2**80):
        with pytest.raises((ValueError, OverflowError)):
            obj.setChannel(channel)
        assert obj.channel == 0
    initial = audio_server.getNumberOfStreams()
    stream = obj._getStream()
    obj.mul = obj
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial - 1
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('kind', ['MidiAdsr', 'MidiDelAdsr', 'MidiLinseg'])
def test_envelope_checked_sources_and_cycles(audio_server, kind):
    source = pyo.Sig(.5)
    constructor = getattr(pyo, kind + '_base')
    args = (source[0], [(0, 0), (.01, 1), (.03, 0)]) if kind == 'MidiLinseg' else (source[0],)
    obj = constructor(*args)
    for bad in (None, object(), .25):
        with pytest.raises((TypeError, AttributeError, ValueError)):
            obj.input = bad
        assert obj.input is source[0]
    with pytest.raises(TypeError):
        del obj.input
    audio_server.beginResamplingBlock(-2)
    try:
        short = pyo.Sig(0)
    finally:
        audio_server.endResamplingBlock()
    with pytest.raises((TypeError, ValueError)):
        obj.setInput(short[0])
    if kind != 'MidiLinseg':
        for method, field in [('setAttack', 'attack'), ('setDecay', 'decay'),
                              ('setSustain', 'sustain'), ('setRelease', 'release'), ('setExp', 'exp')]:
            previous = getattr(obj, field)
            for bad in (object(), float('nan'), float('inf')):
                with pytest.raises((TypeError, ValueError)):
                    getattr(obj, method)(bad)
                assert getattr(obj, field) == previous
        obj.setAttack(0)
        obj.setDecay(0)
        obj.setRelease(0)
        obj.setSustain(2)
        assert obj.attack == pytest.approx(.000001)
        assert obj.decay == pytest.approx(.000001)
        assert obj.release == pytest.approx(.000001)
        assert obj.sustain == 1
    stream = obj._getStream()
    obj.input = obj
    del obj
    gc.collect()
    assert not stream.isPlaying()


@pytest.mark.parametrize('constructor', [pyo.CtlScan_base, pyo.CtlScan2_base, pyo.RawMidi_base])
def test_callback_validation_cycles_and_owner_retention(audio_server, constructor):
    initial = audio_server.getNumberOfStreams()
    for bad in (None, object(), 1):
        with pytest.raises(TypeError):
            constructor(bad)
        assert audio_server.getNumberOfStreams() == initial

    class Callback:
        def __call__(self, *args):
            pass
    callback = Callback()
    obj = constructor(callback)
    callback.owner = obj
    stream = obj._getStream()
    with pytest.raises(TypeError):
        obj.setFunction(object())
    del obj, callback
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()


def test_callback_replacement_injection_and_destruction_during_render(audio_server):
    calls = []
    holder = {}

    def replacement(status, first, second):
        calls.append(('new', status, first, second))

    def original(status, first, second):
        calls.append(('old', status, first, second))
        holder['owner'].setFunction(replacement)
        audio_server.addMidiEvent(0xB1, 9, 99)
        gc.collect()

    obj = pyo.RawMidi_base(original)
    holder['owner'] = obj
    stream = obj._getStream()
    del obj
    control = pyo.Midictl_base(9)
    audio_server.addMidiEvent(0xB0, 7, 2)
    audio_server.addMidiEvent(0xB0, 8, 3)
    audio_server.start()
    try:
        audio_server.process()
        assert calls == [('old', 0xB0, 7, 2), ('new', 0xB0, 8, 3)]
        assert control._getStream().getValue() == pytest.approx(99 / 127)
        def destruction(status, first, second):
            calls.append(('drop', status, first, second))
            holder.pop('owner', None)
            gc.collect()
        holder['owner'].setFunction(destruction)
        audio_server.addMidiEvent(0xB0, 10, 4)
        audio_server.addMidiEvent(0xB0, 11, 5)
        audio_server.process()
        assert calls[-2:] == [('drop', 0xB0, 10, 4), ('drop', 0xB0, 11, 5)]
        assert not stream.isPlaying()
    finally:
        audio_server.stop()


def test_scanner_reset_and_print_reentry(audio_server, capsys):
    calls = []
    holder = {}

    def callback(number):
        calls.append(number)
        holder['scanner'].reset()

    obj = pyo.CtlScan_base(callback, 1)
    holder['scanner'] = obj
    audio_server.addMidiEvent(0xB0, 7, 20)
    audio_server.addMidiEvent(0xB1, 7, 30)
    audio_server.start()
    try:
        audio_server.process()
        assert calls == [7, 7]
        printed = capsys.readouterr().out
        assert printed.count('ctl number : -1') == 2
        obj.setToprint(0)
        audio_server.addMidiEvent(0xB0, 8, 20)
        audio_server.process()
        assert 'ctl number' not in capsys.readouterr().out
    finally:
        audio_server.stop()


@pytest.mark.parametrize('kind', ['Notein', 'NoteinTrig'])
def test_note_views_validate_and_retain_handler(audio_server, kind):
    owner = pyo.MidiNote_base(3)
    constructor = getattr(pyo, kind + '_base')
    initial = audio_server.getNumberOfStreams()
    for args in [(object(),), (owner, -1), (owner, 3), (owner, 0, 2)]:
        with pytest.raises((TypeError, ValueError)):
            constructor(*args)
        assert audio_server.getNumberOfStreams() == initial
    del args
    view = constructor(owner)
    handler_stream, output = owner._getStream(), view._getStream()
    del owner
    gc.collect()
    assert handler_stream.isPlaying()
    del view
    gc.collect()
    assert not handler_stream.isPlaying() and not output.isPlaying()


def test_note_handler_filters_queue_and_arithmetic_expansion(audio_server):
    initial = audio_server.getNumberOfStreams()
    for kwargs in ({'voices': 0}, {'voices': -1}, {'voices': 2**31 - 1}, {'scale': 3}, {'channel': 17}):
        with pytest.raises((ValueError, OverflowError)):
            pyo.MidiNote_base(**kwargs)
        assert audio_server.getNumberOfStreams() == initial
    notes = pyo.Notein(poly=2, mul=[.5, 1])
    assert len(notes['pitch']) == len(notes['velocity']) == 2
    audio_server.start()
    try:
        audio_server.process()
        audio_server.addMidiEvent(0x90, 60, 64)
        audio_server.addMidiEvent(0x90, 64, 127)
        audio_server.process()
        assert notes['pitch'].get(all=True) == [64, 60]
        assert notes['velocity'].get(all=True) == pytest.approx([.5, 64 / 127])
        expanded = pyo.Dummy([notes._base_objs[i * 2 + 1] for i in range(4)])
        assert expanded.get(all=True) == pytest.approx([.5, 64 / 127, .5, 64 / 127])
        for pitch, velocity in [(-1, 10), (128, 10), (60, 128)]:
            with pytest.raises(ValueError):
                notes._base_handler.addMidiEvent(pitch, velocity)
        notes._base_handler.setFirstVelocity(110)
        assert notes._base_handler.first_velocity == 110
        notes._base_handler.setLastVelocity(50)
        assert notes._base_handler.first_velocity == 50 and notes._base_handler.last_velocity == 110
    finally:
        audio_server.stop()


def test_linseg_prepared_points_and_completion_owner(audio_server):
    gate = pyo.Sig(0)
    points = [(0, 0), (.0013, 1), (.0037, .4), (.0091, 0)]
    obj = pyo.MidiLinseg_base(gate[0], points, 2)
    reference = pyo.MidiLinseg_base(gate[0], list(points), 2)
    points[:] = [(0, 9)]
    for bad in ([], [()], [[0, 1]], [(0, object())], [(float('nan'), 1)]):
        with pytest.raises((TypeError, ValueError)):
            obj.setList(bad)
    trigger = obj._getTriggerStream()
    stream = obj._getStream()
    del obj
    gc.collect()
    assert stream.isPlaying()
    gate.value = .8
    audio_server.start()
    try:
        for _ in range(4):
            audio_server.process()
            assert stream.getValue() == reference._getStream().getValue()
        gate.value = 0
        for _ in range(4):
            audio_server.process()
            assert stream.getValue() == reference._getStream().getValue()
    finally:
        audio_server.stop()
    del trigger
    gc.collect()
    assert not stream.isPlaying()


@pytest.mark.parametrize('factor', [-2, 2])
def test_resampling_snapshot_and_handler_shape(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    try:
        gate = pyo.Sig(.5)
        handler = pyo.MidiNote_base(2)
        view = pyo.Notein_base(handler, 0, 1)
        trigger = pyo.NoteinTrig_base(handler, 0, 0)
        ctl = pyo.Midictl_base(7)
        adsr = pyo.MidiAdsr_base(gate[0])
        delayed = pyo.MidiDelAdsr_base(gate[0])
        line = pyo.MidiLinseg_base(gate[0], [(0, 0), (.01, 1), (.02, 0)])
    finally:
        audio_server.endResamplingBlock()
    with pytest.raises(ValueError):
        pyo.Notein_base(handler)
    audio_server.start()
    try:
        audio_server.addMidiEvent(0xB0, 7, 100)
        audio_server.process()
        assert ctl._getStream().getValue() == pytest.approx(100 / 127)
        assert adsr._getStream().isPlaying() and delayed._getStream().isPlaying()
        assert line._getStream().isPlaying() and trigger._getStream().isPlaying()
    finally:
        audio_server.stop()


def test_scheduled_midi_updates_stop_and_resume(audio_server):
    obj = pyo.Midictl_base(7)
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.play(delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.addMidiEvent(0xB0, 7, 64)
            audio_server.process()
            assert obj._getStream().getValue() == 0
        audio_server.addMidiEvent(0xB0, 7, 100)
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(100 / 127)
        for _ in range(3):
            audio_server.process()
        assert not obj._getStream().isPlaying()
        assert obj._getStream().getValue() == 0
        obj.play()
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(100 / 127)
    finally:
        audio_server.stop()


def test_callback_exception_reporting_keeps_rendering(audio_server, capsys):
    calls = []
    def callback(status, first, second):
        calls.append((status, first, second))
        raise ValueError('midi callback test')
    obj = pyo.RawMidi_base(callback)
    audio_server.addMidiEvent(0xB0, 7, 20)
    audio_server.addMidiEvent(0xB0, 8, 30)
    audio_server.start()
    try:
        audio_server.process()
        assert len(calls) == 2
        assert capsys.readouterr().err.count('ValueError: midi callback test') == 2
        assert obj._getStream().isPlaying()
    finally:
        audio_server.stop()


def test_facade_point_validation_preserves_properties(audio_server):
    source = pyo.Sig(0)
    points = [(0, 0), (.01, 1), (.02, 0)]
    obj = pyo.MidiLinseg(source, points)
    for bad in ([], [()], [[0, 1]], [(0, float('nan'))], [(0, object())]):
        with pytest.raises((TypeError, ValueError)):
            obj.setList(bad)
        assert obj.list is points
    initial = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.MidiLinseg(source, [])
    assert audio_server.getNumberOfStreams() == initial
