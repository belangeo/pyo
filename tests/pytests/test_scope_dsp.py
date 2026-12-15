"""Scope remains in pyo while sharing native stream scheduling and lifetime utilities."""
import gc
import math

import pytest
import pyo


def test_scope_surviving_stream_and_source(audio_server):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sine_base(440)
    scope = pyo.Scope_base(source, .001)
    scope.play()
    stream = scope._getStream()
    del source
    gc.collect()
    audio_server.start()
    audio_server.process()
    assert stream.isPlaying()
    assert stream.getValue() == 0
    del scope
    gc.collect()
    assert not stream.isPlaying()
    assert audio_server.getNumberOfStreams() == before
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_scope_collects_callback_cycle(audio_server):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sig(.2)
    scope = pyo.Scope_base(source[0], .001)
    scope.setFunc(lambda owner=scope: owner.display())
    del source, scope
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('invalid', [None, object(), 7])
def test_scope_bad_input_does_not_register(audio_server, invalid):
    before = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, AttributeError)):
        pyo.Scope_base(invalid)
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('length', [0, -1, math.inf, math.nan])
def test_scope_bad_length_leaves_state_intact(audio_server, length):
    source = pyo.Sig(.2)
    before = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Scope_base(source[0], length)
    scope = pyo.Scope_base(source[0], .001)
    assert audio_server.getNumberOfStreams() == before + 1
    with pytest.raises(ValueError):
        scope.setLength(length)
    scope.play()
    audio_server.start()
    audio_server.process()


def test_scope_callback_replacement_and_error_recovery(audio_server, capsys):
    source = pyo.Sig(.2)
    scope = pyo.Scope_base(source[0], .001)
    calls = []

    def second():
        calls.append('second')

    def first():
        calls.append('first')
        scope.setFunc(second)
        raise ValueError('scope callback test')

    scope.setFunc(first)
    scope.play()
    audio_server.start()
    for _ in range(3):
        audio_server.process()
    assert calls[0] == 'first' and 'second' in calls
    assert 'scope callback test' in capsys.readouterr().err
    with pytest.raises(TypeError):
        scope.setFunc(None)
    audio_server.process()
    assert calls[-1] == 'second'


def test_scope_initialized_display_and_large_length(audio_server):
    source = pyo.Sig(.2)
    scope = pyo.Scope_base(source[0], 1e30)
    scope.setWidth(3)
    scope.setHeight(100)
    assert scope.display() == [(0, 50), (1, 50), (2, 50)]
    scope.setLength(1e-30)
    scope.play()
    audio_server.start()
    audio_server.process()


def test_scope_resampling_configuration_snapshot(audio_server):
    audio_server.beginResamplingBlock(2)
    try:
        source = pyo.Sine_base(440)
        scope = pyo.Scope_base(source, .001)
    finally:
        audio_server.endResamplingBlock()
    scope.play()
    source.play()
    callbacks = []
    scope.setFunc(lambda: callbacks.append(1))
    audio_server.start()
    audio_server.process()
    assert callbacks == []
    audio_server.process()
    assert callbacks == [1]


def test_scope_callback_can_release_last_owner(audio_server):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sine_base(440)
    scope = pyo.Scope_base(source, .001)
    stream = scope._getStream()
    owner = [scope]

    def release():
        owner.clear()
        gc.collect()

    scope.setFunc(release)
    scope.play()
    del scope, source
    audio_server.start()
    audio_server.process()
    audio_server.process()
    gc.collect()
    assert not stream.isPlaying()
    assert audio_server.getNumberOfStreams() == before


def test_scope_facade_callback_and_collection(audio_server):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sine([440, 660])
    points = []
    scope = pyo.Scope(source, length=.001, function=points.append)
    audio_server.start()
    for _ in range(3):
        audio_server.process()
    assert points and len(points[0]) == 2
    assert all(len(channel) == 500 for channel in points[0])
    del source, scope
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
