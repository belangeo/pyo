"""Envelope timing, point preparation, scheduling and native adapter regressions."""
import gc
import math

import pytest
import pyo

NAMES = ['Fader', 'Adsr', 'Linseg', 'Expseg']
POINTS = [(0, .2), (.01, .8), (.023, .1)]


def make_object(name, **kwargs):
    return getattr(pyo, name + '_base')(*([POINTS.copy()] if name.endswith('seg') else []), **kwargs)


@pytest.mark.parametrize('name', ['Linseg', 'Expseg'])
@pytest.mark.parametrize('points', [None, (), [], [1], [[0, 1]], [(0,)], [(0, object())], [('x', 1)]])
def test_invalid_points_constructor_and_transaction(audio_server, name, points):
    before = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, ValueError)):
        getattr(pyo, name + '_base')(points)
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    obj = make_object(name)
    previous = obj.pointslist
    with pytest.raises((TypeError, ValueError)):
        obj.setList(points)
    assert obj.pointslist is previous
    with pytest.raises(TypeError):
        del obj.pointslist
    obj.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(obj._getStream().getValue())


@pytest.mark.parametrize('name', ['Linseg', 'Expseg'])
def test_initial_list_alias_and_checked_property(audio_server, name):
    points = POINTS.copy()
    obj = getattr(pyo, name + '_base')(points, initToFirstVal=1)
    assert obj._getStream().getValue() == pytest.approx(.2)
    points[0] = (0, .35)
    reference = getattr(pyo, name + '_base')(points.copy())
    obj.play()
    reference.play()
    audio_server.start()
    audio_server.process()
    assert obj._getStream().getValue() == reference._getStream().getValue()
    updated = [(0, .9), (.03, .7)]
    obj.pointslist = updated
    assert obj.pointslist is updated
    obj.play()
    obj.pause()
    audio_server.process()
    assert math.isfinite(obj._getStream().getValue())
    obj.clear()
    assert obj._getStream().getValue() == 0


@pytest.mark.parametrize('name', NAMES)
def test_arithmetic_cycle_and_detachment(audio_server, name):
    before = audio_server.getNumberOfStreams()
    control = pyo.Sig(.7)
    obj = make_object(name)
    obj.mul = control[0]
    control[0].mul = obj
    stream = obj._getStream()
    del obj, control
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    with pytest.raises(RuntimeError, match='no live sample buffer'):
        stream.getValue()


@pytest.mark.parametrize('name', ['Fader', 'Adsr'])
def test_trigger_view_retains_owner(audio_server, name):
    obj = make_object(name)
    before = audio_server.getNumberOfStreams()
    view = obj._getTriggerStream()
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    del view
    gc.collect()
    assert audio_server.getNumberOfStreams() == before - 1


@pytest.mark.parametrize('name', NAMES)
@pytest.mark.parametrize('factor', [2, -2])
def test_effective_configuration_and_short_arithmetic(audio_server, name, factor):
    audio_server.beginResamplingBlock(factor)
    try:
        obj = make_object(name)
    finally:
        audio_server.endResamplingBlock()
    short = pyo.Sine_base(111)
    if factor == 2:
        with pytest.raises((TypeError, ValueError)):
            obj.mul = short
        assert obj.mul == 1
    obj.play(dur=.02, delay=.005)
    audio_server.start()
    for _ in range(8):
        audio_server.process()
    assert math.isfinite(obj._getStream().getValue())


@pytest.mark.parametrize('name', NAMES)
def test_facades_and_consumers(audio_server, name):
    obj = getattr(pyo, name)(POINTS.copy()) if name.endswith('seg') else getattr(pyo, name)()
    obj.play()
    migrated = pyo.Sin(obj)
    legacy = pyo.Tone(obj)
    audio_server.start()
    for _ in range(8):
        audio_server.process()
    assert all(math.isfinite(v) for v in obj.get(all=True) + migrated.get(all=True) + legacy.get(all=True))


@pytest.mark.parametrize('name', ['Linseg', 'Expseg'])
def test_explicit_stop_disables_pause(audio_server, name):
    obj = make_object(name).play()
    obj.stop(wait=.03)
    obj.pause()
    audio_server.start()
    for _ in range(6):
        audio_server.process()
    assert not obj._getStream().isPlaying()


def test_expseg_invalid_initial_time(audio_server):
    for time in [1, math.nan, math.inf]:
        with pytest.raises(ValueError):
            pyo.Expseg_base([(time, .2), (2, .7)])
