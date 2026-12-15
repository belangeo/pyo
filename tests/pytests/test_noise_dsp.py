"""Noise behavior, shared RNG ordering, checked native settings and provider lifetimes."""
import gc
import math

import pytest
import pyo


NOISE_TYPES = [pyo.Noise_base, pyo.PinkNoise_base, pyo.BrownNoise_base]


@pytest.mark.parametrize('constructor', NOISE_TYPES)
@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_native_arithmetic_and_transactional_updates(audio_server, constructor, parameter):
    obj, control = constructor(), pyo.Sig(.3)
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
        with pytest.raises((AttributeError, TypeError)):
            delattr(obj, identity)


@pytest.mark.parametrize('constructor', NOISE_TYPES)
@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_cycles_detach_surviving_wrappers(audio_server, constructor, parameter):
    initial = audio_server.getNumberOfStreams()
    obj = constructor().play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('constructor', NOISE_TYPES)
def test_retained_providers_and_detached_short_sources(audio_server, constructor):
    obj = constructor().play()
    control, offset = pyo.Sig(0), pyo.Sig(.2)
    obj.mul, obj.add = control[0], offset[0]
    del control, offset
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.2)
    finally:
        audio_server.stop()
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for parameter in ('mul', 'add'):
        previous = getattr(obj, parameter)
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short[0])
        assert getattr(obj, parameter) is previous
    provider = constructor()
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    for parameter in ('mul', 'add'):
        with pytest.raises((TypeError, RuntimeError)):
            setattr(obj, parameter, Detached())


@pytest.mark.parametrize('value', [-1, 2, 2**80, 1.2, None])
def test_rejected_type_updates_preserve_settings(audio_server, value):
    obj = pyo.Noise_base()
    obj.setType(1)
    for update in (lambda: obj.setType(value), lambda: setattr(obj, 'type', value)):
        with pytest.raises((TypeError, ValueError, OverflowError)):
            update()
        assert obj.type == 1
    with pytest.raises(TypeError):
        del obj.type
    obj.type = 0
    assert obj.type == 0


@pytest.mark.parametrize('value', [-1, 2, [1, 2], [], [0, 1.2]])
def test_facade_validates_entire_type_list(audio_server, value):
    obj = pyo.Noise(mul=[.1, .2])
    obj.setType([0, 1])
    with pytest.raises((TypeError, ValueError)):
        obj.setType(value)
    assert obj.type == [0, 1]
    assert [base.type for base in obj.getBaseObjects()] == [0, 1]


@pytest.mark.parametrize('constructor', NOISE_TYPES)
def test_scheduling_and_stop_restart(audio_server, constructor):
    obj = constructor()
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(1, delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.process()
            assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().getValue() != 0
        for _ in range(4):
            audio_server.process()
        assert not obj._getStream().isPlaying()
        assert obj._getStream().getValue() == 0
        obj.play()
        audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
        assert obj._getStream().getValue() != 0
    finally:
        audio_server.stop()


@pytest.mark.parametrize('constructor', [pyo.Noise, pyo.PinkNoise, pyo.BrownNoise])
@pytest.mark.parametrize('factor', [2, -2])
def test_resampling_snapshots_and_facade_expansion(audio_server, constructor, factor):
    audio_server.beginResamplingBlock(factor)
    obj = constructor(mul=[.1, .2], add=.01)
    frames = audio_server.getBufferSize()
    tables = [pyo.DataTable(frames) for _ in range(2)]
    recorders = [pyo.TableRec(obj[i], table, fadetime=0).play() for i, table in enumerate(tables)]
    audio_server.endResamplingBlock()
    assert len(obj.getBaseObjects()) == 2
    audio_server.start()
    try:
        audio_server.process()
        for table in tables:
            samples = table.getTable()
            assert len(samples) == frames
            assert all(math.isfinite(value) for value in samples)
            assert any(value != 0 for value in samples)
    finally:
        audio_server.stop()


@pytest.mark.parametrize('constructor', NOISE_TYPES)
@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_failed_constructor_preserves_shared_rng_and_registry(constructor, parameter):
    def render(fail):
        server = pyo.Server(sr=8000, buffersize=17, audio='manual').boot()
        server.setGlobalSeed(12345)
        noise = pyo.Noise()
        count = server.getNumberOfStreams()
        if fail:
            with pytest.raises((TypeError, AttributeError)):
                constructor(**{parameter: object()})
            gc.collect()
            assert server.getNumberOfStreams() == count
        # Same-family constructor counters and shared draws both affect the continuation.
        continuation = constructor().play()
        server.start()
        values = []
        for _ in range(8):
            server.process()
            values.append((noise.get(), continuation._getStream().getValue()))
        server.stop()
        server.shutdown()
        return values
    assert render(False) == render(True)
