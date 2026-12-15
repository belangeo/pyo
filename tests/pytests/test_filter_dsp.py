"""Native filter behavior, control ownership and checked configuration."""
import gc
import math

import pytest
import pyo


CONTROLS = {
    'Biquad': ['freq', 'q'], 'Biquadx': ['freq', 'q'], 'Biquada': [],
    'EQ': ['freq', 'q', 'boost'], 'Port': ['risetime', 'falltime'],
    'Tone': ['freq'], 'Atone': ['freq'], 'DCBlock': [],
    'Allpass': ['delay', 'feedback'], 'Allpass2': ['freq', 'bw'],
    'Phaser': ['freq', 'spread', 'q', 'feedback'],
    'Vocoder': ['freq', 'spread', 'q', 'slope'],
    'SVF': ['freq', 'q', 'type'], 'SVF2': ['freq', 'q', 'shelf', 'type'],
    'Average': [], 'Reson': ['freq', 'q'], 'Resonx': ['freq', 'q'],
    'ButLP': ['freq'], 'ButHP': ['freq'], 'ButBP': ['freq', 'q'],
    'ButBR': ['freq', 'q'], 'ComplexRes': ['freq', 'decay'], 'MoogLP': ['freq', 'res'],
}


def make_filter(name, source, **kwargs):
    args = {'input': source[0]}
    if name in ('Biquadx', 'Resonx', 'Vocoder'):
        args['stages'] = 3
    if name == 'Vocoder':
        args['input2'] = source[0]
    if name == 'Phaser':
        args['num'] = 4
    if name == 'Average':
        args['size'] = 9
    if name == 'Allpass':
        args.update(delay=.003, maxDelay=.02)
    if name == 'Biquada':
        coefficients = pyo.Sig([.5, .1, .05, 1, -.2, .1])
        args.update(zip(('b0', 'b1', 'b2', 'a0', 'a1', 'a2'), coefficients.getBaseObjects()))
        args.update(mul=1, add=0)
    args.update(kwargs)
    return getattr(pyo, name + '_base')(**args)


@pytest.mark.parametrize('name', CONTROLS)
def test_native_controls_and_sources(audio_server, name):
    source, replacement = pyo.Sig(.2), pyo.Sig(.3)
    obj = make_filter(name, source)
    for prop in ('input', *CONTROLS[name]):
        previous = getattr(obj, prop)
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, prop, object())
        assert getattr(obj, prop) == previous
        setattr(obj, prop, replacement[0])
        assert getattr(obj, prop) is replacement[0]
        if prop != 'input':
            setattr(obj, prop, .25)
            assert getattr(obj, prop) == .25
        with pytest.raises(TypeError):
            delattr(obj, prop)
    if name == 'Vocoder':
        obj.input2 = replacement[0]
        assert obj.input2 is replacement[0]
    if name == 'Biquada':
        for prop in ('b0', 'b1', 'b2', 'a0', 'a1', 'a2'):
            setattr(obj, prop, replacement[0])
            assert getattr(obj, prop) is replacement[0]
            with pytest.raises((AttributeError, TypeError)):
                setattr(obj, prop, object())
            assert getattr(obj, prop) is replacement[0]
    obj.mul = replacement[0]
    obj.add = .1
    assert obj.mul is replacement[0]
    assert obj.add == pytest.approx(.1)
    with pytest.raises((AttributeError, TypeError)):
        obj.server = None
    with pytest.raises((AttributeError, TypeError)):
        obj.stream = None


@pytest.mark.parametrize('name', CONTROLS)
def test_filter_lifetime_and_cycles(audio_server, name):
    source = pyo.Sig(.2)
    obj = make_filter(name, source).play()
    stream = obj._getStream()
    del source
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert stream.isPlaying()
        obj.stop()
        audio_server.process()
        assert stream.getValue() == 0
        obj.play()
        audio_server.process()
        assert stream.isPlaying()
    finally:
        audio_server.stop()
    count = audio_server.getNumberOfStreams()
    obj.input = obj
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() < count
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name,key', [
    ('Biquadx', 'stages'), ('Resonx', 'stages'), ('Vocoder', 'stages'),
    ('Average', 'size'), ('Phaser', 'num'),
])
@pytest.mark.parametrize('value', [0, -1, 2**31-1])
def test_invalid_dimensions(audio_server, name, key, value):
    source = pyo.Sig(.1)
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        make_filter(name, source, **{key: value})
    assert audio_server.getNumberOfStreams() == count
    obj = make_filter(name, source)
    if key != 'num':
        with pytest.raises(ValueError):
            getattr(obj, 'set' + key.title())(value)
        getattr(obj, 'set' + key.title())(5)


@pytest.mark.parametrize('name,limit', [('Biquad', 5), ('Biquadx', 5), ('EQ', 3)])
def test_checked_integer_type(audio_server, name, limit):
    source = pyo.Sig(.1)
    with pytest.raises(ValueError):
        make_filter(name, source, type=limit)
    obj = make_filter(name, source)
    for value in (-1, limit, 2**40):
        with pytest.raises(ValueError):
            obj.setType(value)
    obj.setType(1)


@pytest.mark.parametrize('maximum', [0, -1, math.inf, math.nan, 1e30])
def test_invalid_allpass_ring(audio_server, maximum):
    source = pyo.Sig(.1)
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        make_filter('Allpass', source, maxDelay=maximum)
    assert audio_server.getNumberOfStreams() == count


def test_checked_svf2_order_and_nan(audio_server):
    source = pyo.Sig(.1)
    obj = make_filter('SVF2', source)
    obj.setOrder(list(range(10)))
    for order in ([10], [-1], [0, object()], [2**40]):
        with pytest.raises((TypeError, ValueError)):
            obj.setOrder(order)
    with pytest.raises(ValueError):
        obj.type = math.nan
    assert obj.type == 0
    obj.setOrder([2, 1, 0])
    obj.type = pyo.Sig(math.nan)[0]
    obj.play()
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2])
@pytest.mark.parametrize('name', CONTROLS)
def test_filter_resampling_snapshot(audio_server, factor, name):
    audio_server.beginResamplingBlock(factor)
    source = pyo.Sig(.2)
    obj = make_filter(name, source).play()
    audio_server.endResamplingBlock()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().isPlaying()
        assert math.isfinite(obj._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('name,method,prop,invalid', [
    ('Biquad', 'setType', 'type', [1, 5]),
    ('Biquadx', 'setType', 'type', [1, 5]),
    ('EQ', 'setType', 'type', [1, 3]),
    ('Biquadx', 'setStages', 'stages', [2, 0]),
    ('Resonx', 'setStages', 'stages', [2, 0]),
    ('Vocoder', 'setStages', 'stages', [2, 0]),
    ('Average', 'setSize', 'size', [2, 0]),
])
def test_facade_rejects_before_any_native_update(audio_server, name, method, prop, invalid):
    source = pyo.Sig([.1, .2])
    obj = getattr(pyo, name)(source, source) if name == 'Vocoder' else getattr(pyo, name)(source)
    before = getattr(obj, prop)
    with pytest.raises(ValueError):
        getattr(obj, method)(invalid)
    assert getattr(obj, prop) == before
    getattr(obj, method)(1)
    assert getattr(obj, prop) == 1


@pytest.mark.parametrize('name,prop', [('Allpass', 'delay'), ('SVF2', 'type')])
def test_nan_facade_edit_preserves_controls(audio_server, name, prop):
    source = pyo.Sig([.1, .2])
    obj = getattr(pyo, name)(source)
    before = getattr(obj, prop)
    with pytest.raises(ValueError):
        setattr(obj, prop, [.2, math.nan])
    assert getattr(obj, prop) == before
