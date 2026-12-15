"""Input crossfade behavior, native source slots, scheduling and provider ownership."""
import gc
import weakref

import pytest
import pyo


def test_checked_slots_and_transactional_replacement(audio_server):
    first, second, third = [pyo.Sig(value)[0] for value in (.25, .75, -.5)]
    obj = pyo.InputFader_base(first).play()
    assert obj.input1 is first and obj.input2 == 0.0
    obj.setInput(second, .03)
    assert obj.input1 is first and obj.input2 is second
    for bad in (None, 0, [], object()):
        with pytest.raises((TypeError, AttributeError, ValueError)):
            obj.setInput(bad, 0)
        assert obj.input1 is first and obj.input2 is second
    with pytest.raises(TypeError):
        obj.setInput(third, object())
    for parameter in ('input1', 'input2'):
        previous = getattr(obj, parameter)
        with pytest.raises((TypeError, AttributeError)):
            setattr(obj, parameter, object())
        assert getattr(obj, parameter) is previous
        with pytest.raises(TypeError):
            delattr(obj, parameter)
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)
    obj.setInput(third, -.01)
    assert obj.input1 is third and obj.input2 is second
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == -.5
        obj.input1 = first
        audio_server.process()
        assert obj._getStream().getValue() == .25
        obj.input2 = third
        # Slot assignment does not change the completed fade's direction.
        audio_server.process()
        assert obj._getStream().getValue() == .25
    finally:
        audio_server.stop()


def test_failed_updates_preserve_fade_progress(audio_server):
    first, second = pyo.Sig(.25), pyo.Sig(.75)
    obj = pyo.InputFader_base(first[0]).play()
    reference = pyo.InputFader_base(first[0]).play()
    obj.setInput(second[0], .07)
    reference.setInput(second[0], .07)
    audio_server.start()
    try:
        for _ in range(10):
            audio_server.process()
            assert obj._getStream().getValue() == reference._getStream().getValue()
            with pytest.raises((TypeError, AttributeError)):
                obj.setInput(object(), 0)
    finally:
        audio_server.stop()


def test_both_source_slots_retain_providers_until_replaced(audio_server):
    class Provider:
        def __init__(self, value):
            self.source = pyo.Sig(value)[0]

        def _getStream(self):
            return self.source._getStream()

    first, second, third = [Provider(value) for value in (.25, .75, -.5)]
    first_ref, second_ref = weakref.ref(first), weakref.ref(second)
    obj = pyo.InputFader_base(first).play()
    obj.setInput(second, -1)
    del first, second
    audio_server.start()
    try:
        audio_server.process()
        gc.collect()
        assert first_ref() is not None and second_ref() is not None
        assert obj._getStream().getValue() == .75
        obj.setInput(third, -1)
        gc.collect()
        assert first_ref() is None and second_ref() is not None
        audio_server.process()
        assert obj._getStream().getValue() == -.5
        obj.setInput(third, -1)
        gc.collect()
        assert second_ref() is None
    finally:
        audio_server.stop()


@pytest.mark.parametrize('slot', ['input1', 'input2', 'setInput'])
def test_cycles_detach_surviving_streams(audio_server, slot):
    source = pyo.Sig(.25)
    initial = audio_server.getNumberOfStreams()
    obj = pyo.InputFader_base(source[0]).play()
    stream = obj._getStream()
    if slot == 'setInput':
        obj.setInput(obj, .01)
    else:
        setattr(obj, slot, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_failed_construction_and_detached_sources(audio_server):
    initial = audio_server.getNumberOfStreams()
    for bad in (None, object(), [], .25):
        with pytest.raises((TypeError, AttributeError, ValueError)):
            pyo.InputFader_base(bad)
        assert audio_server.getNumberOfStreams() == initial
    provider = pyo.Sine_base()
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    with pytest.raises((TypeError, RuntimeError)):
        pyo.InputFader_base(Detached())
    source = pyo.Sig(.25)
    obj = pyo.InputFader_base(source[0])
    for slot in ('input1', 'input2', 'setInput'):
        with pytest.raises((TypeError, RuntimeError)):
            if slot == 'setInput':
                obj.setInput(Detached())
            else:
                setattr(obj, slot, Detached())
    assert obj.input1 is source[0] and obj.input2 == 0.0


@pytest.mark.parametrize('factor', [-2, 2])
def test_resampling_snapshots_and_rejected_short_streams(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    try:
        first, second = pyo.Sig(.25), pyo.Sig(.75)
        obj = pyo.InputFader(first)
        obj.setInput(second, 0)
    finally:
        audio_server.endResamplingBlock()
    audio_server.beginResamplingBlock(-4)
    try:
        short = pyo.Sig(-.5)
    finally:
        audio_server.endResamplingBlock()
    for slot in ('input1', 'input2', 'setInput'):
        with pytest.raises((TypeError, ValueError)):
            if slot == 'setInput':
                obj[0].setInput(short[0], 0)
            else:
                setattr(obj[0], slot, short[0])
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        assert obj.get() == .75
        obj.stop()
        audio_server.process()
        assert obj.get() == 0
        obj.play()
        audio_server.process()
        assert obj.get() == .75
    finally:
        audio_server.stop()


def test_out_duration_delay_and_channel_expansion(audio_server):
    source = pyo.Sig([.25, .75])
    obj = pyo.InputFader(source)
    assert len(obj) == 2
    obj.setInput(pyo.Sig([-.25, -.75]), fadetime=-1)
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(1, dur=2 * block_time, delay=2 * block_time)
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.process()
            assert obj.get(all=True) == [0, 0]
        audio_server.process()
        assert obj.get(all=True) == [-.25, -.75]
        for _ in range(3):
            audio_server.process()
        assert obj.get(all=True) == [0, 0]
        assert all(not base._getStream().isPlaying() for base in obj.getBaseObjects())
    finally:
        audio_server.stop()
