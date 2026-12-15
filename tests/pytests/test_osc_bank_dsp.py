"""OscBank behavior, block controls, live tables, checked ownership and scheduling."""
import gc
import math

import pytest
import pyo


CONTROLS = ['freq', 'spread', 'slope', 'frndf', 'frnda', 'arndf', 'arnda', 'mul', 'add']


@pytest.mark.parametrize('parameter', CONTROLS)
def test_native_controls_and_transactional_updates(audio_server, parameter):
    table, control = pyo.HarmTable(), pyo.Sig(.3)
    obj = pyo.OscBank_base(table[0])
    setattr(obj, parameter, control[0])
    assert getattr(obj, parameter) is control[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    setattr(obj, parameter, 1.23456789123)
    assert getattr(obj, parameter) == 1.23456789123
    for identity in ('server', 'stream', 'num'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)


@pytest.mark.parametrize('parameter', CONTROLS)
def test_cycles_detach_surviving_wrappers(audio_server, parameter):
    initial = audio_server.getNumberOfStreams()
    obj = pyo.OscBank_base(pyo.HarmTable()[0]).play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('parameter', CONTROLS)
def test_rejected_short_and_detached_controls(audio_server, parameter):
    table = pyo.HarmTable()
    obj = pyo.OscBank_base(table[0])
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    previous = getattr(obj, parameter)
    with pytest.raises((TypeError, ValueError)):
        setattr(obj, parameter, short[0])
    assert getattr(obj, parameter) == previous
    provider = pyo.Sig(.3)
    stream = provider[0]._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    with pytest.raises((TypeError, RuntimeError)):
        setattr(obj, parameter, Detached())


@pytest.mark.parametrize('num', [0, -1, 2**80])
def test_invalid_partial_counts_leave_registry_unchanged(audio_server, num):
    table = pyo.HarmTable()
    initial = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, OverflowError)):
        pyo.OscBank_base(table[0], num=num)
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial


@pytest.mark.parametrize('num', [0, -1, [3, 0], [], [3, 1.5]])
def test_facade_checks_complete_count_lists(audio_server, num):
    table = pyo.HarmTable()
    initial = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.OscBank(table, num=num)
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial


def test_live_table_replacement_and_retained_providers(audio_server):
    table = pyo.DataTable(3, init=[.25] * 3)
    replacement = pyo.DataTable(5, init=[-.4] * 5)
    control = pyo.Sig(0)
    obj = pyo.OscBank_base(table[0], freq=control[0], num=1).play()
    assert obj.getTable() is table[0].getTableStream()
    assert obj.table is obj.getTable()
    original = obj.table
    with pytest.raises((TypeError, AttributeError, ValueError)):
        obj.table = object()
    assert obj.table is original
    with pytest.raises(TypeError):
        del obj.table
    del table, control
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.25)
        obj.setTable(replacement[0])
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(-.4)
        replacement.replace([.6] * 7)
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.6)
        del replacement
        gc.collect()
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.6)
    finally:
        audio_server.stop()


@pytest.mark.parametrize('value', [None, 1.2, 2**80])
def test_checked_jitter_updates(audio_server, value):
    obj = pyo.OscBank_base(pyo.HarmTable()[0], fjit=1)
    with pytest.raises((TypeError, OverflowError)):
        obj.setFjit(value)
    assert obj.fjit == 1
    with pytest.raises((TypeError, OverflowError)):
        obj.fjit = value
    assert obj.fjit == 1
    with pytest.raises(TypeError):
        del obj.fjit
    for value in (2, -1, 0, 1):
        obj.fjit = value
        assert obj.fjit == value


@pytest.mark.parametrize('factor', [2, -2])
def test_effective_configuration_facade_and_scheduling(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    frames = audio_server.getBufferSize()
    table = pyo.HarmTable()
    control = pyo.Sig(.3)
    obj = pyo.OscBank(table, freq=[173, 211], num=[1, 5], frnda=control, arnda=.4, fjit=True)
    targets = [pyo.DataTable(frames) for _ in range(2)]
    recorders = [pyo.TableRec(obj[i], target, fadetime=0).play() for i, target in enumerate(targets)]
    audio_server.endResamplingBlock()
    del table, control
    gc.collect()
    assert [base.num for base in obj.getBaseObjects()] == [1, 5]
    audio_server.start()
    try:
        audio_server.process()
        for target in targets:
            values = target.getTable()
            assert len(values) == frames
            assert all(math.isfinite(value) for value in values)
            assert any(value != 0 for value in values)
        obj.stop()
        audio_server.process()
        assert not obj.isPlaying()
        obj.play()
        audio_server.process()
        assert obj.isPlaying()
    finally:
        audio_server.stop()


def test_delay_duration_and_bounded_phase_reads(audio_server):
    table = pyo.DataTable(1, init=[.25])
    obj = pyo.OscBank_base(table[0], freq=-audio_server.getSamplingRate(), num=1)
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.out(1, delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.process()
            assert obj._getStream().getValue() == 0
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(.25)
        for _ in range(4):
            audio_server.process()
        assert not obj._getStream().isPlaying()
        obj.play()
        for freq in (1e30, -1e30, float('nan'), float('inf')):
            obj.setFreq(freq)
            audio_server.process()
            assert obj._getStream().getValue() == pytest.approx(.25)
    finally:
        audio_server.stop()


@pytest.mark.parametrize('parameter', CONTROLS + ['table', 'num', 'fjit'])
def test_failed_constructors_preserve_rng_and_family_counter(parameter):
    def render(fail):
        server = pyo.Server(sr=8000, buffersize=17, audio='manual').boot()
        server.setGlobalSeed(12345)
        table = pyo.HarmTable()
        noise = pyo.Noise()
        count = server.getNumberOfStreams()
        if fail:
            args = {'num': 0} if parameter == 'num' else {parameter: object()}
            if parameter != 'table':
                args['table'] = table[0]
            with pytest.raises((TypeError, AttributeError, ValueError)):
                pyo.OscBank_base(**args)
            gc.collect()
            assert server.getNumberOfStreams() == count
        continuation = pyo.OscBank(table, num=5, fjit=True, frnda=.3, arnda=.6)
        server.start()
        values = []
        for _ in range(8):
            server.process()
            values.append((noise.get(), continuation.get()))
        server.stop()
        server.shutdown()
        return values
    assert render(False) == render(True)
