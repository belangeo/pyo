"""Waveguide reverb behavior, stereo ownership and checked adapters."""
import gc

import pytest
import pyo


@pytest.mark.parametrize('name,parameter', [('WGVerb', 'input'), ('WGVerb', 'feedback'),
    ('WGVerb', 'cutoff'), ('WGVerb', 'mix'), ('WGVerb', 'mul'), ('WGVerb', 'add'),
    ('STReverb', 'input'), ('STReverb', 'inpos'), ('STReverb', 'revtime'),
    ('STReverb', 'cutoff'), ('STReverb', 'mix')])
def test_checked_properties(audio_server, name, parameter):
    source, control = pyo.Sig(.2), pyo.Sig(.4)
    obj = getattr(pyo, name + '_base')(source[0])
    setattr(obj, parameter, control[0])
    assert getattr(obj, parameter) is control[0]
    with pytest.raises((TypeError, ValueError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.1)
    audio_server.endResamplingBlock()
    with pytest.raises((TypeError, ValueError, AttributeError)):
        setattr(obj, parameter, short[0])
    assert getattr(obj, parameter) is control[0]


@pytest.mark.parametrize('name', ['WGVerb', 'STReverb'])
def test_cycles_and_constructor_unwind(audio_server, name):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    factory = getattr(pyo, name + '_base')
    with pytest.raises((TypeError, ValueError, AttributeError)):
        factory(source[0], cutoff=object())
    obj = factory(source[0])
    stream = obj._getStream()
    if name == 'STReverb':
        view = pyo.STRev_base(obj, 0)
        obj.input = view
        del view
    else:
        obj.input = obj
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_stereo_owner_and_channel_validation(audio_server):
    source = pyo.Sig(.3)
    producer = pyo.STReverb_base(source[0], mix=0)
    for channel in [-1, 2, 100000]:
        with pytest.raises((TypeError, ValueError)):
            pyo.STRev_base(producer, channel)
    with pytest.raises(TypeError):
        pyo.STRev_base(source[0], 0)
    producer.play()
    left = pyo.STRev_base(producer, 0, mul=2, add=.1).play()
    right = pyo.STRev_base(producer, 1).play()
    assert left.mainSplitter is producer
    with pytest.raises((AttributeError, TypeError)):
        left.mainSplitter = source[0]
    del producer
    gc.collect()
    audio_server.start()
    audio_server.process()
    assert left._getStream().getValue() == pytest.approx(.4)
    assert right._getStream().getValue() == pytest.approx(.15)


def test_room_size_validation_and_stream_identity(audio_server):
    source = pyo.Sig(.3)
    obj = pyo.STReverb_base(source[0])
    for value in [float('nan'), float('inf'), object()]:
        with pytest.raises((TypeError, ValueError)):
            obj.setRoomSize(value)
    for name in ['server', 'stream']:
        with pytest.raises((TypeError, AttributeError)):
            setattr(obj, name, None)
    obj.setRoomSize(.25)
    obj.setRoomSize(4)
    obj.play()
    audio_server.start()
    audio_server.process()


@pytest.mark.parametrize('kind', ['WGVerb', 'STRev'])
@pytest.mark.parametrize('operation', ['multiply', 'add', 'divide', 'subtract'])
def test_arithmetic_and_retained_controls(audio_server, kind, operation):
    source, control = pyo.Sig(.4), pyo.Sig(2)
    if kind == 'WGVerb':
        obj = pyo.WGVerb_base(source[0], mix=0).play()
        expected = .4
    else:
        producer = pyo.STReverb_base(source[0], inpos=.25, mix=0).play()
        obj = pyo.STRev_base(producer, 0).play()
        expected = .3
    {'multiply': obj.setMul, 'add': obj.setAdd,
     'divide': obj.setDiv, 'subtract': obj.setSub}[operation](control[0])
    del control
    gc.collect()
    audio_server.start()
    audio_server.process()
    expected = {'multiply': expected * 2, 'add': expected + 2,
                'divide': expected / 2, 'subtract': expected - 2}[operation]
    assert obj._getStream().getValue() == pytest.approx(expected)
