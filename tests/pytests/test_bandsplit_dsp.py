"""Band producer behavior, component ownership and checked Python adapters."""
import gc
import math
import subprocess
import sys

import pytest
import pyo

CASES = [('BandSplitter_base', 'BandSplit_base', (3, 100, 12000), 3),
         ('FourBandMain_base', 'FourBand_base', (), 4),
         ('MultiBandMain_base', 'MultiBand_base', (4,), 4)]


def make_producer(name, source, args):
    return getattr(pyo, name)(source, *args)


@pytest.mark.parametrize('producer_name,view_name,args,bands', CASES)
def test_view_retains_producer_and_source(audio_server, producer_name, view_name, args, bands):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sine_base(1200)
    producer = make_producer(producer_name, source, args)
    view = getattr(pyo, view_name)(producer, bands - 1)
    schedule = producer._getStream()
    stream = view._getStream()
    producer.play()
    view.play()
    del source, producer
    gc.collect()
    assert audio_server.getNumberOfStreams() == before + 3
    audio_server.start()
    audio_server.process()
    assert stream.isPlaying() and math.isfinite(stream.getValue())
    del view
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    assert not schedule.isPlaying() and not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('producer_name,view_name,args,bands', CASES)
def test_duplicate_views_and_view_arithmetic(audio_server, producer_name, view_name, args, bands):
    source = pyo.Sig(.25)
    producer = make_producer(producer_name, source[0], args)
    first = getattr(pyo, view_name)(producer, 0)
    second = getattr(pyo, view_name)(producer, 0, mul=2, add=.1)
    producer.play()
    first.play()
    second.play()
    audio_server.start()
    for _ in range(3):
        audio_server.process()
        assert second._getStream().getValue() == pytest.approx(first._getStream().getValue() * 2 + .1, abs=1e-6)
    first.stop()
    audio_server.process()
    assert first._getStream().getValue() == 0
    assert second._getStream().isPlaying()
    assert second.mul == 2 and second.add == pytest.approx(.1)
    control = pyo.Sig(.7)
    for method, field in [('setMul', 'mul'), ('setDiv', 'mul'), ('setAdd', 'add'), ('setSub', 'add')]:
        getattr(second, method)(control[0])
        assert getattr(second, field) is control[0]
    audio_server.process()


@pytest.mark.parametrize('producer_name,view_name,args,bands', CASES)
def test_source_cycles_collect(audio_server, producer_name, view_name, args, bands):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sig(.25)
    producer = make_producer(producer_name, source[0], args)
    view = getattr(pyo, view_name)(producer, 0)
    source[0].setMul(view)
    del source, producer, view
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('producer_name,view_name,args,bands', CASES)
def test_invalid_producer_and_view_do_not_register(audio_server, producer_name, view_name, args, bands):
    before = audio_server.getNumberOfStreams()
    for invalid in [None, object(), 1]:
        with pytest.raises((TypeError, AttributeError)):
            make_producer(producer_name, invalid, args)
        with pytest.raises(TypeError):
            getattr(pyo, view_name)(invalid)
    source = pyo.Sig(.25)
    producer = make_producer(producer_name, source[0], args)
    for channel in [-1, bands, 2**31 - 1]:
        with pytest.raises(ValueError):
            getattr(pyo, view_name)(producer, channel)
    assert audio_server.getNumberOfStreams() == before + 2


@pytest.mark.parametrize('producer_name,view_name,args,bands', CASES)
def test_input_replacement_is_transactional(audio_server, producer_name, view_name, args, bands):
    source = pyo.Sig(.25)
    replacement = pyo.Sig(-.25)
    producer = make_producer(producer_name, source[0], args)
    producer.input = replacement[0]
    assert producer.input is replacement[0]
    for invalid in [None, object(), producer]:
        with pytest.raises((TypeError, AttributeError, ValueError)):
            producer.input = invalid
        assert producer.input is replacement[0]
    with pytest.raises(TypeError):
        del producer.input


@pytest.mark.parametrize('producer_name,view_name,args,bands', CASES)
def test_scheduling_and_snapshot_views(audio_server, producer_name, view_name, args, bands):
    audio_server.beginResamplingBlock(2)
    try:
        source = pyo.Sine_base(1234)
        producer = make_producer(producer_name, source, args)
    finally:
        audio_server.endResamplingBlock()
    # Views use the producer snapshot even when constructed after the resampling block.
    view = getattr(pyo, view_name)(producer, 0)
    producer.play()
    block = audio_server.getBufferSize() / audio_server.getSamplingRate()
    view.play(dur=block, delay=block)
    audio_server.start()
    for _ in range(4):
        audio_server.process()
    assert not view._getStream().isPlaying()
    view.out(0)
    audio_server.process()
    assert view._getStream().isPlaying()
    short = pyo.Sine_base(222)
    with pytest.raises((TypeError, ValueError)):
        producer.input = short


@pytest.mark.parametrize('bands', [0, -1])
def test_band_splitter_invalid_dimensions(audio_server, bands):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.BandSplitter_base(source[0], bands, 100, 12000)
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('q', [0, -1, math.nan, math.inf])
def test_band_splitter_scalar_q_retains_prepared_coefficients(audio_server, q):
    source = pyo.Sig(.2)
    producer = pyo.BandSplitter_base(source[0], 3, 100, 12000)
    producer.setQ(q)
    assert math.isnan(producer.q) if math.isnan(q) else producer.q == q
    producer.play()
    view = pyo.BandSplit_base(producer, 0)
    view.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(view._getStream().getValue())


def test_explicit_scalar_q_initialization_is_deterministic(audio_server):
    source = pyo.Sig(.25)
    implicit = pyo.BandSplitter_base(source[0], 3, 100, 12000)
    explicit = pyo.BandSplitter_base(source[0], 3, 100, 12000, 2.3)
    a = pyo.BandSplit_base(implicit, 1)
    b = pyo.BandSplit_base(explicit, 1)
    for obj in [implicit, explicit, a, b]:
        obj.play()
    audio_server.start()
    for _ in range(3):
        audio_server.process()
        assert a._getStream().getValue() == b._getStream().getValue()
    assert explicit.q == 2.3


def test_multiband_frequency_conversion_failure_is_transactional(audio_server):
    source = pyo.Sine(3000)
    producer = pyo.MultiBandMain_base(source[0], 4)
    reference = pyo.MultiBandMain_base(source[0], 4)
    a = pyo.MultiBand_base(producer, 2)
    b = pyo.MultiBand_base(reference, 2)
    for obj in [producer, reference, a, b]:
        obj.play()
    audio_server.start()
    for frequencies in [[300, object(), 3000], [300, math.nan, 3000], [300, math.inf, 3000]]:
        with pytest.raises((TypeError, ValueError)):
            producer.setFrequencies(frequencies)
        audio_server.process()
        assert a._getStream().getValue() == b._getStream().getValue()
    # Preserve legacy ignored wrong lengths/types and finite caller order.
    for ignored in [None, (100, 500, 2000), [100, 500]]:
        assert producer.setFrequencies(ignored) is None
    producer.setFrequencies([2000, 500, 100])


@pytest.mark.parametrize('bands,normalized', [(0, 2), (1, 2), (17, 16)])
def test_multiband_band_count_clamping(audio_server, bands, normalized):
    source = pyo.Sig(.2)
    producer = pyo.MultiBandMain_base(source[0], bands)
    pyo.MultiBand_base(producer, normalized - 1)
    with pytest.raises(ValueError):
        pyo.MultiBand_base(producer, normalized)


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_facade_channel_order_and_interoperability(module):
    program = r'''
import importlib, math, sys
p = importlib.import_module(sys.argv[1])
s = p.Server(sr=48000, buffersize=17, audio='manual').boot()
source = p.Sine([350, 3200], mul=.2)
facades = [(p.BandSplit(source, num=3), 3, p.BandSplit_base),
           (p.FourBand(source), 4, p.FourBand_base),
           (p.MultiBand(source, num=5), 5, p.MultiBand_base)]
comparisons = []
for facade, bands, constructor in facades:
    assert len(facade) == bands * 2
    for band in range(bands):
        for input_index, producer in enumerate(facade._base_players):
            view = constructor(producer, band)
            view.play()
            comparisons.append((facade[band * 2 + input_index], view))
legacy = [p.Tone(facade.mix(2), freq=2000) for facade, _, _ in facades]
math_views = [p.Sin(facade) for facade, _, _ in facades]
s.start()
for _ in range(6):
    s.process()
    for expanded, view in comparisons:
        assert expanded._getStream().getValue() == view._getStream().getValue()
assert all(math.isfinite(value) for obj in legacy + math_views for value in obj.get(all=True))
facades[0][0].setQ(.7)
facades[1][0].setFreq2(1300)
facades[2][0].setFrequencies([100, 500, 2000, 6000])
s.process()
s.shutdown()
'''
    run = subprocess.run([sys.executable, '-c', program, module],
                         capture_output=True, text=True, timeout=60)
    assert run.returncode == 0, run.stdout + run.stderr
