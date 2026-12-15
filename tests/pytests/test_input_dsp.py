"""Input channel/arithmetic behavior, capture publication, resampling bounds and lifetimes."""
import ctypes
import gc

import pytest
import pyo


def capture(server):
    return (ctypes.c_float * (server.getBufferSize() * server._server.getIchnls())).from_address(
        int(server.getInputAddr(), 16))


@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_native_arithmetic_and_transactional_replacement(audio_server, parameter):
    obj, control = pyo.Input_base(0), pyo.Sig(.3)
    setattr(obj, parameter, control[0])
    assert getattr(obj, parameter) is control[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    setattr(obj, parameter, 1.23456789123)
    assert getattr(obj, parameter) == 1.23456789123
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)


@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_cycles_detach_stream_wrappers(audio_server, parameter):
    initial = audio_server.getNumberOfStreams()
    obj = pyo.Input_base(0).play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_capture_changes_providers_and_facade(audio_server):
    samples = capture(audio_server)
    control = pyo.Sig(.5)
    obj = pyo.Input_base(1, control[0], control[0]).play()
    facade = pyo.Input([0, 1], mul=.7, add=.01)
    del control
    gc.collect()
    audio_server.start()
    try:
        for left, right in ((.2, .4), (-.3, .5), (.1, -.2)):
            for i in range(audio_server.getBufferSize()):
                samples[i * 2] = left
                samples[i * 2 + 1] = right
            audio_server.process()
            assert obj._getStream().getValue() == pytest.approx(right * .5 + .5)
            assert facade.get(all=True) == pytest.approx([left * .7 + .01, right * .7 + .01])
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2])
def test_effective_configuration_prefix_and_bounded_tail(audio_server, factor):
    samples = capture(audio_server)
    base_frames = audio_server.getBufferSize()
    for i in range(base_frames):
        samples[i * 2] = .25
        samples[i * 2 + 1] = .5
    audio_server.beginResamplingBlock(factor)
    frames = audio_server.getBufferSize()
    obj = pyo.Input(1, mul=.7, add=.01)
    target = pyo.DataTable(frames)
    recorder = pyo.TableRec(obj, target, fadetime=0).play()
    audio_server.endResamplingBlock()
    audio_server.start()
    try:
        audio_server.process()
        expected = [.36] * min(base_frames, frames) + [.01] * max(0, frames - base_frames)
        assert target.getTable() == pytest.approx(expected, abs=2e-7)
    finally:
        audio_server.stop()


def test_scheduled_delay_duration_and_out(audio_server):
    samples = capture(audio_server)
    for i in range(len(samples)):
        samples[i] = .2
    obj = pyo.Input_base(0)
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(1, delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.process()
            assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.2)
        for _ in range(4):
            audio_server.process()
        assert not obj._getStream().isPlaying()
        assert obj._getStream().getValue() == 0
        obj.play()
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.2)
    finally:
        audio_server.stop()


def test_reboot_republishes_capture_buffer(audio_server):
    old = pyo.Input_base(0)
    audio_server.shutdown()
    audio_server.boot(newBuffer=False)
    samples = capture(audio_server)
    for i in range(len(samples)):
        samples[i] = .3
    obj = pyo.Input_base(0).play()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.3)
    finally:
        audio_server.stop()
    audio_server.shutdown()
    audio_server.setIchnls(3)
    audio_server.boot()
    samples = capture(audio_server)
    for i in range(len(samples)):
        samples[i] = .75
    replacement = pyo.Input_base(2).play()
    audio_server.start()
    try:
        audio_server.process()
        assert replacement._getStream().getValue() == pytest.approx(.75)
    finally:
        audio_server.stop()


def test_reusing_changed_capture_dimensions_is_rejected(audio_server):
    audio_server.shutdown()
    audio_server.setIchnls(3)
    with pytest.raises(ValueError):
        audio_server.boot(newBuffer=False)
    audio_server.boot()
    assert audio_server._server.getIchnls() == 3


def test_invalid_arithmetic_constructors_leave_registry(audio_server):
    count = audio_server.getNumberOfStreams()
    for kwargs in ({'mul': object()}, {'add': object()}, {'chnl': 2**40}):
        with pytest.raises((TypeError, AttributeError, OverflowError)):
            pyo.Input_base(**kwargs)
        gc.collect()
        assert audio_server.getNumberOfStreams() == count


def test_detached_and_mismatched_controls(audio_server):
    obj = pyo.Input_base(0)
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for parameter in ('mul', 'add'):
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short[0])
    provider = pyo.Input_base(0)
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    for parameter in ('mul', 'add'):
        with pytest.raises((TypeError, RuntimeError)):
            setattr(obj, parameter, Detached())
