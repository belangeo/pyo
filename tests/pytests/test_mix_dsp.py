"""Ordered mix behavior, prepared sources, arithmetic, routing and ownership."""
import gc
import weakref

import pytest
import pyo


def test_empty_duplicate_sources_and_checked_properties(audio_server):
    source = pyo.Sig(.25)
    inputs = [source[0], source[0]]
    obj = pyo.Mix_base(inputs, mul=2, add=.125).play()
    assert obj.input is inputs and obj.mul == 2 and obj.add == .125
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == 1.125
        for parameter in ('input', 'mul', 'add'):
            previous = getattr(obj, parameter)
            for bad in (object(), None):
                with pytest.raises((TypeError, ValueError, AttributeError)):
                    setattr(obj, parameter, bad)
                assert getattr(obj, parameter) == previous
            with pytest.raises(TypeError):
                delattr(obj, parameter)
        for identity in ('server', 'stream'):
            with pytest.raises((AttributeError, TypeError)):
                setattr(obj, identity, None)
        obj.input = []
        audio_server.process()
        assert obj._getStream().getValue() == .125
        obj.setInput(inputs)
        obj.setDiv(4)
        obj.setSub(.5)
        audio_server.process()
        assert obj._getStream().getValue() == -.375
        obj.mul = source[0]
        obj.add = source[0]
        assert obj.mul is source[0] and obj.add is source[0]
        audio_server.process()
        assert obj._getStream().getValue() == .375
    finally:
        audio_server.stop()


def test_prepared_membership_and_provider_streams(audio_server):
    class Provider:
        def __init__(self, value):
            self.source = pyo.Sig(value)[0]
            self.calls = 0

        def _getStream(self):
            self.calls += 1
            return self.source._getStream()

    first, second = Provider(.25), Provider(.75)
    first_ref = weakref.ref(first)
    inputs = [first]
    obj = pyo.Mix_base(inputs).play()
    assert first.calls == 1
    inputs[:] = [second]
    audio_server.start()
    try:
        for _ in range(4):
            audio_server.process()
        assert obj._getStream().getValue() == .25
        assert first.calls == 1 and second.calls == 0
        del first
        gc.collect()
        assert first_ref() is not None
        obj.setInput(inputs)
        gc.collect()
        assert first_ref() is None and second.calls == 1
        second.source.value = .5
        for _ in range(4):
            audio_server.process()
        assert obj._getStream().getValue() == .5
        assert second.calls == 1
        inputs[:] = [object()]
        with pytest.raises((TypeError, AttributeError)):
            obj.setInput(inputs)
        audio_server.process()
        assert obj._getStream().getValue() == .5
    finally:
        audio_server.stop()


@pytest.mark.parametrize('parameter', ['input', 'mul', 'add'])
def test_collected_cycles_detach_surviving_streams(audio_server, parameter):
    source = pyo.Sig(.25)
    initial = audio_server.getNumberOfStreams()
    obj = pyo.Mix_base([source[0]]).play()
    stream = obj._getStream()
    setattr(obj, parameter, [obj] if parameter == 'input' else obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_provider_cycle_and_mutated_original_list(audio_server):
    class Provider:
        def __init__(self):
            self.source = pyo.Sig(.25)[0]

        def _getStream(self):
            return self.source._getStream()

    provider = Provider()
    inputs = [provider]
    obj = pyo.Mix_base(inputs).play()
    provider.consumer = obj
    stream = obj._getStream()
    inputs.clear()
    del provider, obj
    gc.collect()
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_constructor_rejection_leaves_no_registered_streams(audio_server):
    source = pyo.Sig(.25)
    initial = audio_server.getNumberOfStreams()
    for bad in (None, object(), (), source[0], [None], [source[0], object()]):
        with pytest.raises((TypeError, ValueError, AttributeError)):
            pyo.Mix_base(bad)
        assert audio_server.getNumberOfStreams() == initial
    for parameter in ('mul', 'add'):
        with pytest.raises((TypeError, AttributeError)):
            pyo.Mix_base([source[0]], **{parameter: object()})
        assert audio_server.getNumberOfStreams() == initial


@pytest.mark.parametrize('factor', [-2, 2])
def test_resampling_and_short_detached_sources(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    try:
        source = pyo.Sig(.25)
        obj = pyo.Mix_base([source[0], source[0]]).play()
    finally:
        audio_server.endResamplingBlock()
    audio_server.beginResamplingBlock(-4)
    try:
        short = pyo.Sig(.75)
    finally:
        audio_server.endResamplingBlock()
    with pytest.raises((TypeError, ValueError)):
        obj.setInput([short[0]])
    for parameter in ('mul', 'add'):
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short[0])
    provider = pyo.Sine_base()
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    with pytest.raises((TypeError, RuntimeError)):
        obj.input = [Detached()]
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == .5
        obj.stop()
        audio_server.process()
        assert obj._getStream().getValue() == 0
        obj.play()
        audio_server.process()
        assert obj._getStream().getValue() == .5
    finally:
        audio_server.stop()


def test_self_references_read_previous_output_block(audio_server):
    source = pyo.Sig(.25)
    obj = pyo.Mix_base([source[0]], mul=.5).play()
    obj.input = [obj, source[0], obj]
    audio_server.start()
    try:
        for block in range(5):
            audio_server.process()
            assert obj._getStream().getValue() == (block + 1) * .125
    finally:
        audio_server.stop()


def test_out_scheduling_and_reverse_arithmetic(audio_server):
    source = pyo.Sig(.25)
    obj = pyo.Mix_base([source[0], source[0]])
    added, subtracted = obj + .25, obj - .125
    multiplied, divided = obj * .5, obj / 2
    for item in (added, subtracted, multiplied, divided):
        item.play()
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(1, dur=2 * block_time, delay=2 * block_time)
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.process()
            assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().getValue() == .5
        assert [item._getStream().getValue() for item in (added, subtracted, multiplied, divided)] == [
            .75, .375, .25, .25
        ]
        for _ in range(3):
            audio_server.process()
        assert not obj._getStream().isPlaying()
        assert obj._getStream().getValue() == 0
    finally:
        audio_server.stop()
