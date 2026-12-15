"""Freeverb behavior, reset/stop behavior, source ownership and native configuration."""
import gc
import math

import pytest
import pyo


@pytest.mark.parametrize('parameter', ['size', 'damp', 'mix', 'mul', 'add'])
def test_native_backed_controls_and_transactional_replacement(audio_server, parameter):
    source, control = pyo.Sig(.2), pyo.Sig(.3)
    obj = pyo.Freeverb_base(source[0])
    assert obj.size == obj.damp == obj.mix == .5
    setattr(obj, parameter, control[0])
    assert getattr(obj, parameter) is control[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    # Properties return the unclipped native double value; kernels perform clipping.
    setattr(obj, parameter, 1.23456789123)
    assert getattr(obj, parameter) == 1.23456789123
    obj.input = control[0]
    assert obj.input is control[0]
    with pytest.raises((TypeError, AttributeError)):
        obj.input = object()
    assert obj.input is control[0]
    with pytest.raises(TypeError):
        del obj.input
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)


@pytest.mark.parametrize('parameter', ['input', 'size', 'damp', 'mix', 'mul', 'add'])
def test_gc_cycles_and_detached_wrappers(audio_server, parameter):
    source = pyo.Sig(.2)
    initial = audio_server.getNumberOfStreams()
    obj = pyo.Freeverb_base(source[0]).play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_provider_ownership_and_reverse_arithmetic(audio_server):
    source = pyo.Sig(.2)
    control = pyo.Sig(.3)
    obj = pyo.Freeverb_base(source[0], control[0], control[0], control[0]).play()
    obj.setDiv(control[0])
    obj.setSub(control[0])
    del source, control
    gc.collect()
    audio_server.start()
    try:
        for _ in range(10):
            audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
    finally:
        audio_server.stop()


def test_reset_and_stopped_tail(audio_server):
    source = pyo.Sig(.2)
    obj = pyo.Freeverb(source, size=.8, damp=.2, bal=1)
    audio_server.start()
    try:
        for _ in range(30):
            audio_server.process()
        assert obj.get() != 0
        obj.stop()
        source.value = 0
        for _ in range(10):
            audio_server.process()
        assert obj.get() == 0
        obj.play()
        audio_server.process()
        assert obj.get() != 0
        before = obj.get()
        obj.reset()
        assert obj.get() == before
        assert obj.isPlaying()
        assert obj.size == .8 and obj.damp == .2 and obj.bal == 1
        audio_server.process()
        assert obj.get() == 0
    finally:
        audio_server.stop()


def test_delay_duration_and_out(audio_server):
    source = pyo.Sig(.2)
    obj = pyo.Freeverb_base(source[0], mix=0)
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.2)
        for _ in range(4):
            audio_server.process()
        assert not obj._getStream().isPlaying()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2])
def test_effective_configuration_snapshot(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    source, control = pyo.Sig(.2), pyo.Sig(.3)
    obj = pyo.Freeverb(source, size=control, damp=control, bal=0)
    audio_server.endResamplingBlock()
    obj.setSize(.7)
    obj.setDamp(.2)
    audio_server.start()
    try:
        for _ in range(5):
            audio_server.process()
        assert obj.get() == pytest.approx(.2)
        obj.setBal(1)
        for _ in range(12):
            audio_server.process()
        assert math.isfinite(obj.get())
        obj.reset()
        assert obj.isPlaying()
    finally:
        audio_server.stop()


def test_invalid_connections_leave_no_registered_stream(audio_server):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    for kwargs in ({'input': object()}, {'input': source[0], 'size': object()},
                   {'input': source[0], 'damp': object()}, {'input': source[0], 'mix': object()},
                   {'input': source[0], 'mul': object()}, {'input': source[0], 'add': object()}):
        with pytest.raises((TypeError, AttributeError)):
            pyo.Freeverb_base(**kwargs)
        gc.collect()
        assert audio_server.getNumberOfStreams() == count


def test_mismatched_and_detached_controls(audio_server):
    source = pyo.Sig(.2)
    obj = pyo.Freeverb_base(source[0])
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for parameter in ('input', 'size', 'damp', 'mix', 'mul', 'add'):
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short[0])
    provider = pyo.Freeverb_base(source[0])
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    with pytest.raises((TypeError, RuntimeError, ValueError)):
        obj.input = Detached()
    assert obj.input is source[0]


def test_rejected_small_rate_does_not_register():
    server = pyo.Server(sr=1, buffersize=8, audio='manual').boot()
    try:
        source = pyo.Sig(.2)
        count = server.getNumberOfStreams()
        with pytest.raises(ValueError):
            pyo.Freeverb_base(source[0])
        gc.collect()
        assert server.getNumberOfStreams() == count
    finally:
        server.shutdown()
