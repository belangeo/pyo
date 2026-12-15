"""Delay-family compatibility and checked native binding regressions."""
import gc
import math

import pytest
import pyo

PARAMETERS = {'Delay': ['delay', 'feedback'], 'SDelay': ['delay'], 'Delay1': [],
              'Waveguide': ['freq', 'dur'], 'AllpassWG': ['freq', 'feed', 'detune'],
              'SmoothDelay': ['delay', 'feedback']}


@pytest.mark.parametrize('name', PARAMETERS)
def test_connections_and_properties(audio_server, name):
    source = pyo.Sig(.25)
    obj = getattr(pyo, name + '_base')(source[0])
    for parameter in PARAMETERS[name]:
        value = 300 if parameter == 'freq' else .01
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


@pytest.mark.parametrize('name,keyword', [('Delay', 'maxdelay'), ('SDelay', 'maxdelay'),
                                        ('SmoothDelay', 'maxdelay'), ('Waveguide', 'minfreq'),
                                        ('AllpassWG', 'minfreq')])
@pytest.mark.parametrize('value', [0, -1, float('nan'), float('inf'), 1e300])
def test_invalid_dimensions(audio_server, name, keyword, value):
    source = pyo.Sig(0)
    before = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, OverflowError, MemoryError)):
        getattr(pyo, name + '_base')(source[0], **{keyword: value})
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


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


def test_crossfade_validation(audio_server):
    source = pyo.Sig(.2)
    obj = pyo.SmoothDelay_base(source[0], crossfade=.001)
    obj.setCrossfade(.003)
    for value in [math.nan, math.inf, -math.inf, 1e300]:
        with pytest.raises(ValueError):
            obj.setCrossfade(value)
        with pytest.raises(ValueError):
            pyo.SmoothDelay_base(source[0], crossfade=value)
