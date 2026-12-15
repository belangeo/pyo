"""LFO waveform behavior, shared RNG order, native controls, reset and source ownership."""
import gc
import math

import pytest
import pyo


@pytest.mark.parametrize('parameter', ['freq', 'sharp', 'mul', 'add'])
def test_native_controls_and_transactional_replacement(audio_server, parameter):
    obj, control = pyo.LFO_base(), pyo.Sig(.3)
    assert obj.freq == 100 and obj.sharp == .5 and obj.type == 0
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


@pytest.mark.parametrize('parameter', ['freq', 'sharp', 'mul', 'add'])
def test_source_cycles_detach_wrappers(audio_server, parameter):
    initial = audio_server.getNumberOfStreams()
    obj = pyo.LFO_base().play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_retained_providers_reverse_arithmetic_and_reset(audio_server):
    frequency, sharpness = pyo.Sig(317), pyo.Sig(.7)
    control = pyo.Sig(.3)
    obj = pyo.LFO_base(frequency[0], sharpness[0], 6).play()
    obj.setDiv(control[0])
    obj.setSub(control[0])
    del frequency, sharpness, control
    gc.collect()
    audio_server.start()
    try:
        for _ in range(12):
            audio_server.process()
        previous = obj._getStream().getValue()
        obj.reset()
        assert obj._getStream().getValue() == previous
        assert obj._getStream().isPlaying()
        audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
        obj.setType(7)
        assert obj.type == 7
        audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('waveform', [-1, 8, 2**40])
def test_rejected_types_preserve_native_state_and_registry(audio_server, waveform):
    obj = pyo.LFO_base(type=6)
    for update in (lambda: obj.setType(waveform), lambda: setattr(obj, 'type', waveform)):
        with pytest.raises((ValueError, OverflowError)):
            update()
        assert obj.type == 6
    count = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, OverflowError)):
        pyo.LFO_base(type=waveform)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('waveform', [-1, 8, [3, 8], []])
def test_facade_validates_all_types_before_updates(audio_server, waveform):
    obj = pyo.LFO(type=[0, 6])
    previous = [base.type for base in obj.getBaseObjects()]
    with pytest.raises(ValueError):
        obj.setType(waveform)
    assert obj.type == [0, 6]
    assert [base.type for base in obj.getBaseObjects()] == previous
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.LFO(type=waveform)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('factor', [2, -2])
def test_snapshot_and_facade_stop_restart(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    freq, sharp = pyo.Sig(317), pyo.Sig(.7)
    obj = pyo.LFO(freq, sharp, type=7)
    audio_server.endResamplingBlock()
    obj.setFreq(211)
    obj.setSharp(.5)
    audio_server.start()
    try:
        for _ in range(6):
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


def test_delay_duration_and_out(audio_server):
    obj = pyo.LFO_base(type=7)
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(1, delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.process()
            assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().isPlaying()
        for _ in range(4):
            audio_server.process()
        assert not obj._getStream().isPlaying()
        assert obj._getStream().getValue() == 0
    finally:
        audio_server.stop()


def test_invalid_constructors_do_not_register(audio_server):
    count = audio_server.getNumberOfStreams()
    for kwargs in ({'freq': object()}, {'sharp': object()}, {'mul': object()}, {'add': object()}):
        with pytest.raises((TypeError, AttributeError)):
            pyo.LFO_base(**kwargs)
        gc.collect()
        assert audio_server.getNumberOfStreams() == count


def test_detached_and_mismatched_controls(audio_server):
    obj = pyo.LFO_base()
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for param in ('freq', 'sharp', 'mul', 'add'):
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, param, short[0])
    provider = pyo.LFO_base()
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    for param in ('freq', 'sharp', 'mul', 'add'):
        with pytest.raises((TypeError, RuntimeError)):
            setattr(obj, param, Detached())


def test_failed_constructor_preserves_shared_rng():
    def render(fail):
        server = pyo.Server(sr=8000, buffersize=17, audio='manual').boot()
        server.setGlobalSeed(12345)
        noise = pyo.Noise()
        if fail:
            with pytest.raises((TypeError, AttributeError)):
                pyo.LFO_base(freq=object())
        server.start()
        try:
            server.process()
            value = noise.get()
        finally:
            server.stop()
            server.shutdown()
        return value

    assert render(False) == render(True)
