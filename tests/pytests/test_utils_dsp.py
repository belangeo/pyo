"""Utility processor behavior and checked Python ownership boundaries."""
import sys

import pytest
import pyo


NAMES = ['Print', 'Snap', 'Interp', 'SampHold', 'TrackHold', 'Compare', 'Between',
         'Denorm', 'DBToA', 'AToDB', 'Scale', 'CentsToTranspo', 'TranspoToCents',
         'MToF', 'FToM', 'MToT', 'Resample']


def construct(name, source):
    factory = getattr(pyo, name + '_base')
    if name == 'Snap':
        return factory(source[0], [0, 4, 7])
    if name in ['Interp', 'SampHold', 'TrackHold']:
        return factory(source[0], source[0])
    if name == 'Compare':
        return factory(source[0], .5)
    return factory(source[0])


@pytest.mark.parametrize('name', NAMES)
def test_source_ownership(audio_server, name):
    source = pyo.Sig(.5)
    obj = construct(name, source)
    previous = obj.input
    for value in [None, object(), .3]:
        with pytest.raises((AttributeError, TypeError, ValueError)):
            obj.input = value
        assert obj.input is previous
    with pytest.raises(TypeError):
        del obj.input
    with pytest.raises((TypeError, AttributeError)):
        obj.server = None
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    with pytest.raises((TypeError, ValueError)):
        obj.input = short[0]
    assert obj.input is previous


@pytest.mark.parametrize('name,parameter', [('Interp', 'interp'), ('SampHold', 'value'),
    ('TrackHold', 'value'), ('Compare', 'comp'), ('Between', 'min'), ('Between', 'max'),
    ('Scale', 'inmin'), ('Scale', 'inmax'), ('Scale', 'outmin'), ('Scale', 'outmax'), ('Scale', 'exp')])
def test_control_rollback(audio_server, name, parameter):
    source, control = pyo.Sig(.5), pyo.Sig(.2)
    obj = construct(name, source)
    setattr(obj, parameter, control[0])
    assert getattr(obj, parameter) is control[0]
    with pytest.raises((TypeError, ValueError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is control[0]
    setattr(obj, parameter, .4)
    assert getattr(obj, parameter) == pytest.approx(.4)


def test_snap_snapshot_and_validation(audio_server):
    source = pyo.Sig(3)
    choices = [0, 4, 7]
    obj = pyo.Snap_base(source[0], choices)
    choices.clear()
    for invalid in [[], [float('nan')], [object()]]:
        with pytest.raises((TypeError, ValueError)):
            obj.setChoice(invalid)
    audio_server.process()
    obj.setChoice([0, 3, 7])


def test_print_message_validation(audio_server):
    source = pyo.Sig(.5)
    obj = pyo.Print_base(source[0])
    with pytest.raises(TypeError):
        obj.setMessage(object())
    with pytest.raises(ValueError):
        obj.setInterval(float('nan'))
    obj.setMessage('retained')
    audio_server.process()


@pytest.mark.parametrize('name', NAMES)
def test_cycle_collection_unregisters_utilities(audio_server, name):
    import gc
    source = pyo.Sig(.5)
    count = audio_server.getNumberOfStreams()
    obj = construct(name, source)
    stream = obj._getStream()
    obj.input = obj
    del obj, stream
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_print_reentry_keeps_current_input_alive(audio_server, monkeypatch):
    import gc
    sources = [pyo.Sig(.25)]
    replacement = pyo.Sig(.75)
    obj = pyo.Print_base(sources[0][0], interval=0, message='before').play()
    messages = []

    class Output:
        def write(self, message):
            if message:
                messages.append(message)
                obj.input = replacement[0]
                obj.setMessage('after')
                sources.clear()
                gc.collect()

        def flush(self):
            pass

    monkeypatch.setattr(sys, 'stdout', Output())
    audio_server.start()
    audio_server.process()
    assert len(messages) == audio_server.getBufferSize()
    assert all('0.250000' in message for message in messages)
    assert messages[0].startswith('before')
    assert all(message.startswith('after') for message in messages[1:])
    messages.clear()
    audio_server.process()
    assert all('0.750000' in message for message in messages)


@pytest.mark.parametrize('name', NAMES)
def test_failed_construction_unregisters_utilities(audio_server, name):
    import gc
    source = pyo.Sig(.5)
    count = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, ValueError, AttributeError)):
        construct(name, [object()])
    if name != 'Print':
        factory = getattr(pyo, name + '_base')
        args = [source[0]]
        if name == 'Snap':
            args.append([0, 4, 7])
        elif name in ['Interp', 'SampHold', 'TrackHold']:
            args.append(source[0])
        elif name == 'Compare':
            args.append(.5)
        with pytest.raises((TypeError, ValueError, AttributeError)):
            factory(*args, mul=object())
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('name,parameter', [('Interp', 'input2'), ('SampHold', 'controlsig'),
                                           ('TrackHold', 'controlsig')])
def test_secondary_source_rollback(audio_server, name, parameter):
    source = pyo.Sig(.5)
    obj = construct(name, source)
    previous = getattr(obj, parameter)
    with pytest.raises((TypeError, ValueError, AttributeError)):
        setattr(obj, parameter, .25)
    assert getattr(obj, parameter) is previous


def test_snap_pool_edits_preserve_held_pitch(audio_server):
    source = pyo.Sig(3)
    choices = [0, 4, 7]
    obj = pyo.Snap_base(source[0], choices).play()
    audio_server.start()
    audio_server.process()
    assert obj._getStream().getValue() == 4
    choices[:] = [0, 3, 7]
    source.value = 3.1
    audio_server.process()
    assert obj._getStream().getValue() == 4
    obj.setChoice(choices)
    audio_server.process()
    assert obj._getStream().getValue() == 4
    source.value = 3.2
    audio_server.process()
    assert obj._getStream().getValue() == 3


@pytest.mark.parametrize('name', [name for name in NAMES if name not in ['Print', 'Denorm']])
def test_native_arithmetic_connections(audio_server, name):
    source = pyo.Sig(.5)
    baseline = construct(name, source).play()
    adjusted = construct(name, source).play()
    multiplier, offset = pyo.Sig(2), pyo.Sig(.25)
    adjusted.setMul(multiplier[0])
    adjusted.setAdd(offset[0])
    audio_server.start()
    audio_server.process()
    assert adjusted._getStream().getValue() == pytest.approx(
        baseline._getStream().getValue() * 2 + .25)
