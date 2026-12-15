"""Distortion-family compatibility and checked native binding regressions."""
import gc
import math

import pytest
import pyo

PARAMETERS = {'Disto': ['drive', 'slope'], 'Clip': ['min', 'max'],
              'Mirror': ['min', 'max'], 'Wrap': ['min', 'max'],
              'Degrade': ['bitdepth', 'srscale'], 'Min': ['comp'], 'Max': ['comp']}


@pytest.mark.parametrize('name', PARAMETERS)
def test_connections_and_properties(audio_server, name):
    source = pyo.Sig(.25)
    obj = getattr(pyo, name + '_base')(source[0])
    for parameter in PARAMETERS[name]:
        value = 12 if parameter == 'bitdepth' else .01
        method = getattr(obj, 'set' + parameter.capitalize())
        method(value)
        assert getattr(obj, parameter) == value
        control = pyo.Sig(value)
        setattr(obj, parameter, control[0])
        for invalid in [None, object()]:
            with pytest.raises((TypeError, AttributeError, ValueError)):
                method(invalid)
            assert getattr(obj, parameter) is control[0]
        with pytest.raises(TypeError):
            delattr(obj, parameter)
    for invalid in [None, object(), obj]:
        with pytest.raises((TypeError, AttributeError, ValueError)):
            obj.input = invalid
        assert obj.input is source[0]
    replacement = pyo.Sig(-.2)
    obj.input = replacement[0]
    obj.mul = 2
    obj.add = .1
    assert obj.mul == 2 and obj.add == .1
    obj.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(obj._getStream().getValue())


@pytest.mark.parametrize('name', PARAMETERS)
def test_gc_and_detachment(audio_server, name):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sig(.2)
    obj = getattr(pyo, name + '_base')(source[0])
    stream = obj._getStream()
    source[0].mul = obj
    del obj, source
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    with pytest.raises(RuntimeError, match="no live sample buffer"):
        stream.getValue()


@pytest.mark.parametrize('name', PARAMETERS)
def test_facade_and_consumers(audio_server, name):
    source = pyo.Sig([.2, -.3])
    obj = getattr(pyo, name)(source)
    consumer = pyo.Sin(obj)
    legacy = pyo.Tone(obj)
    audio_server.start()
    for _ in range(6):
        audio_server.process()
    assert len(obj.get(all=True)) == 2
    assert all(math.isfinite(v) for v in consumer.get(all=True) + legacy.get(all=True))


@pytest.mark.parametrize('name', PARAMETERS)
@pytest.mark.parametrize('factor', [2, -2])
def test_scheduling_and_resampling_snapshot(audio_server, name, factor):
    audio_server.beginResamplingBlock(factor)
    try:
        source = pyo.Sine_base(440)
        obj = getattr(pyo, name + '_base')(source)
    finally:
        audio_server.endResamplingBlock()
    duration = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.play(dur=duration, delay=duration)
    audio_server.start()
    for _ in range(4):
        audio_server.process()
    assert not obj._getStream().isPlaying()
    assert obj._getStream().getValue() == 0
    obj.out(0)
    audio_server.process()
    assert obj._getStream().isPlaying()
    obj.stop()
    if factor == 2:
        short = pyo.Sine_base(111)
        with pytest.raises((TypeError, ValueError)):
            obj.input = short
        assert obj.input is source


@pytest.mark.parametrize('name', ['Disto', 'Clip', 'Mirror', 'Wrap', 'Degrade', 'Min', 'Max'])
def test_control_short_stream_rejected(audio_server, name):
    audio_server.beginResamplingBlock(2)
    try:
        source = pyo.Sine_base(440)
        obj = getattr(pyo, name + '_base')(source)
    finally:
        audio_server.endResamplingBlock()
    short = pyo.Sine_base(111)
    for parameter in PARAMETERS[name]:
        before = getattr(obj, parameter)
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short)
        assert getattr(obj, parameter) == before


@pytest.mark.parametrize('name', ['Clip', 'Mirror', 'Wrap'])
def test_equal_and_reversed_bounds(audio_server, name):
    source = pyo.Sig(.8)
    obj = getattr(pyo, name + '_base')(source[0], min=.3, max=.3).play()
    audio_server.start()
    audio_server.process()
    assert obj._getStream().getValue() == pytest.approx(.3)
    obj.min = .7
    obj.max = -.1
    audio_server.process()
    expected = -.1 if name == 'Clip' else .3
    assert obj._getStream().getValue() == pytest.approx(expected)


@pytest.mark.parametrize('name', PARAMETERS)
def test_constructor_failure_releases_connections(audio_server, name):
    source = pyo.Sig(.25)
    control = pyo.Sig(.5)
    constructor = getattr(pyo, name + '_base')
    before = audio_server.getNumberOfStreams()
    parameters = PARAMETERS[name]
    kwargs = {parameters[0]: control[0]}
    kwargs[parameters[-1]] = object()
    with pytest.raises((TypeError, AttributeError, ValueError)):
        constructor(source[0], **kwargs)
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    with pytest.raises((TypeError, AttributeError, ValueError)):
        constructor(object())
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('parameter', ['bitdepth', 'srscale'])
def test_degrade_nan_scalar_rejection_is_transactional(audio_server, parameter):
    source = pyo.Sig(.25)
    control = pyo.Sig(12 if parameter == 'bitdepth' else .25)
    obj = pyo.Degrade_base(source[0], **{parameter: control[0]})
    method = getattr(obj, 'set' + parameter.capitalize())
    with pytest.raises(ValueError):
        method(float('nan'))
    assert getattr(obj, parameter) is control[0]
    with pytest.raises(ValueError):
        setattr(obj, parameter, float('nan'))
    assert getattr(obj, parameter) is control[0]
    before = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Degrade_base(source[0], **{parameter: float('nan')})
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    method(12 if parameter == 'bitdepth' else 1)
    assert getattr(obj, parameter) == (12 if parameter == 'bitdepth' else 1)


def test_degrade_invalid_conversion_fallback_and_recovery(audio_server):
    source = pyo.Sig(.25)
    nan_control = pyo.Sig(float('nan'))
    obj = pyo.Degrade_base(source[0], nan_control[0], nan_control[0]).play()
    audio_server.start()
    audio_server.process()
    assert obj._getStream().getValue() == .25
    obj.bitdepth = 32
    obj.srscale = 1
    for value in [1, float('nan'), float('inf'), -float('inf'), 1e30, -1e30]:
        source.value = value
        audio_server.process()
        assert obj._getStream().getValue() == 0
        source.value = .25
        audio_server.process()
        assert obj._getStream().getValue() == .25


@pytest.mark.parametrize('name', PARAMETERS)
def test_numeric_operators_preserve_native_history(audio_server, name):
    source = pyo.Sig(.25)
    obj = getattr(pyo, name + '_base')(source[0]).play()
    audio_server.start()
    for _ in range(6):
        audio_server.process()
    raw = obj._getStream().getValue()
    multiplied = obj * .5
    added = obj + .125
    subtracted = obj - .125
    divided = obj / 2
    for view in [multiplied, added, subtracted, divided]:
        view.play()
    for _ in range(6):
        audio_server.process()
    current = obj._getStream().getValue()
    assert current == pytest.approx(raw, abs=1e-6)
    assert multiplied._getStream().getValue() == pytest.approx(current * .5, abs=1e-6)
    assert added._getStream().getValue() == pytest.approx(current + .125, abs=1e-6)
    assert subtracted._getStream().getValue() == pytest.approx(current - .125, abs=1e-6)
    assert divided._getStream().getValue() == pytest.approx(current / 2, abs=1e-6)
    original = obj
    obj *= 2
    assert obj is original
    obj += .125
    for _ in range(2):
        audio_server.process()
    assert obj._getStream().getValue() == pytest.approx(current * 2 + .125, abs=1e-6)


@pytest.mark.parametrize('name', PARAMETERS)
def test_control_reference_cycles_are_collected(audio_server, name):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sig(.25)
    control = pyo.Sig(.5)
    parameter = PARAMETERS[name][0]
    obj = getattr(pyo, name + '_base')(source[0], **{parameter: control[0]})
    stream = obj._getStream()
    control[0].mul = obj
    del obj, source, control
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    with pytest.raises(RuntimeError, match="no live sample buffer"):
        stream.getValue()
