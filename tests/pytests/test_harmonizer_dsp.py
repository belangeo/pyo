"""Harmonizer behavior, native controls, reset semantics, ownership and scheduling."""
import gc
import math

import pytest
import pyo


@pytest.mark.parametrize('parameter', ['transpo', 'feedback', 'mul', 'add'])
def test_native_controls_and_transactional_replacement(audio_server, parameter):
    source, control = pyo.Sig(.2), pyo.Sig(.3)
    obj = pyo.Harmonizer_base(source[0])
    assert obj.transpo == -7 and obj.feedback == 0
    setattr(obj, parameter, control[0])
    assert getattr(obj, parameter) is control[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    setattr(obj, parameter, 1.23456789123)
    assert getattr(obj, parameter) == 1.23456789123
    obj.input = control[0]
    assert obj.input is control[0]
    with pytest.raises((TypeError, AttributeError)):
        obj.input = object()
    assert obj.input is control[0]
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)


@pytest.mark.parametrize('parameter', ['input', 'transpo', 'feedback', 'mul', 'add'])
def test_gc_cycles_and_detached_wrappers(audio_server, parameter):
    source = pyo.Sig(.2)
    initial = audio_server.getNumberOfStreams()
    obj = pyo.Harmonizer_base(source[0]).play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_provider_ownership_reverse_arithmetic_and_window(audio_server):
    source, control = pyo.Sig(.2), pyo.Sig(.3)
    obj = pyo.Harmonizer_base(source[0], control[0], control[0], .01).play()
    obj.setDiv(control[0])
    obj.setSub(control[0])
    del source, control
    gc.collect()
    obj.setWinsize(.02)
    assert obj.winsize == pytest.approx(.02)
    audio_server.start()
    try:
        for _ in range(12):
            audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
        before = obj._getStream().getValue()
        obj.reset()
        assert obj._getStream().getValue() == before
        assert obj._getStream().isPlaying()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('window', [0, -1, 2, math.inf, math.nan, 1e-300])
def test_rejected_windows_leave_state_and_registry(audio_server, window):
    source = pyo.Sig(.2)
    obj = pyo.Harmonizer_base(source[0], winsize=.03)
    previous = obj.winsize
    for operation in (lambda: obj.setWinsize(window), lambda: setattr(obj, 'winsize', window)):
        with pytest.raises(ValueError):
            operation()
        assert obj.winsize == previous
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Harmonizer_base(source[0], winsize=window)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_delay_duration_and_out(audio_server):
    source = pyo.Sig(.2)
    obj = pyo.Harmonizer_base(source[0], winsize=.01)
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().getValue() == 0
        for _ in range(4):
            audio_server.process()
        assert not obj._getStream().isPlaying()
        assert obj._getStream().getValue() == 0
        obj.play()
        for _ in range(5):
            audio_server.process()
        assert obj._getStream().getValue() != 0
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2, -8])
def test_effective_configuration_snapshot_and_facade(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    source, control = pyo.Sig(.2), pyo.Sig(.3)
    obj = pyo.Harmonizer(source, transpo=control, feedback=control, winsize=.01)
    audio_server.endResamplingBlock()
    obj.setTranspo(5)
    obj.setFeedback(.2)
    obj.setWinsize(.02)
    audio_server.start()
    try:
        for _ in range(12):
            audio_server.process()
        assert math.isfinite(obj.get())
        obj.stop()
        audio_server.process()
        assert obj.get() == 0
        obj.play()
        obj.reset()
        audio_server.process()
        assert math.isfinite(obj.get())
    finally:
        audio_server.stop()


def test_mismatched_and_detached_sources(audio_server):
    source = pyo.Sig(.2)
    obj = pyo.Harmonizer_base(source[0])
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for parameter in ('input', 'transpo', 'feedback', 'mul', 'add'):
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short[0])
    provider = pyo.Harmonizer_base(source[0])
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    for parameter in ('input', 'transpo', 'feedback', 'mul', 'add'):
        with pytest.raises((TypeError, RuntimeError)):
            setattr(obj, parameter, Detached())


def test_invalid_connections_leave_no_registered_stream(audio_server):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    for kwargs in ({'input': object()}, {'input': source[0], 'transpo': object()},
                   {'input': source[0], 'feedback': object()}, {'input': source[0], 'mul': object()},
                   {'input': source[0], 'add': object()}):
        with pytest.raises((TypeError, AttributeError)):
            pyo.Harmonizer_base(**kwargs)
        gc.collect()
        assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('window', [0, -1, 2, math.nan, math.inf, [.02, 0]])
def test_facade_rejected_windows_preserve_all_channels(audio_server, window):
    source = pyo.Sig(.2)
    obj = pyo.Harmonizer(source, winsize=[.01, .03])
    previous = [base.winsize for base in obj.getBaseObjects()]
    with pytest.raises(ValueError):
        obj.setWinsize(window)
    assert obj.winsize == [.01, .03]
    assert [base.winsize for base in obj.getBaseObjects()] == previous
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Harmonizer(source, winsize=window)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
