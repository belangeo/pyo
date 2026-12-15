"""Spectral DSP behavior, component ownership, scheduling, and checked reconfiguration."""
import gc
import math

import pytest
import pyo
from pyo.lib import _core as native


def test_independent_views(audio_server):
    real, imag = pyo.Sig(3), pyo.Sig(4)
    polar = pyo.CarToPol(real, imag)
    magnitude, angle = polar['mag'], polar['ang']
    assert len(polar._base_players) == 1
    magnitude[0].setMul(2)
    audio_server.start()
    try:
        audio_server.process()
        assert magnitude.get() == 10
        assert angle.get() == pytest.approx(math.atan2(4, 3))
        magnitude.stop()
        imag.value = -4
        audio_server.process()
        assert magnitude.get() == 0
        assert angle.get() == pytest.approx(math.atan2(-4, 3))
        magnitude.play()
        audio_server.process()
        assert magnitude.get() == 10
        assert polar.get('ang') == angle.get()
    finally:
        audio_server.stop()


def test_view_retains_producer_and_sources(audio_server):
    source = pyo.Sine(3000)
    fft = pyo.FFT(source, size=16, overlaps=2, wintype=0)
    bins = fft['bin']
    imag = fft['imag']
    producer = fft._base_players[0]
    del fft, source
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        before = bins.get(all=True)
        imag.stop()
        producer.setSize(32, 0)
        gc.collect()
        audio_server.process()
        assert len(bins.get(all=True)) == 2
        assert before[0] >= 0 and bins.get() >= 0
        bins[0].setAdd(100)
        audio_server.process()
        assert bins.get() >= 100
        assert bins.get(all=True)[1] < 100
    finally:
        audio_server.stop()


@pytest.mark.parametrize('size', [0, 1, -2, 3, 2**31 - 1])
def test_invalid_transform_sizes(audio_server, size):
    source = pyo.Sig(1)
    with pytest.raises(ValueError):
        native.FFTMain_base(source[0], size)
    with pytest.raises(ValueError):
        native.IFFT_base(source[0], source[0], size)
    fft = pyo.FFT(source, size=16, overlaps=1)
    with pytest.raises(ValueError):
        fft.size = size
    assert fft.size == 16
    with pytest.raises(ValueError):
        fft._base_players[0].setSize(16, 16)
    with pytest.raises(ValueError):
        native.FFT_base(fft._base_players[0], 3)


@pytest.mark.parametrize('overlaps', [0, -1])
def test_invalid_overlap_count(audio_server, overlaps):
    source = pyo.Sig(1)
    with pytest.raises(ValueError):
        pyo.FFT(source, overlaps=overlaps)
    with pytest.raises(ValueError):
        pyo.IFFT(source, source, overlaps=overlaps)


def test_incomplete_inverse_groups(audio_server):
    source = pyo.Sig([1, 2, 3])
    with pytest.raises(ValueError):
        pyo.IFFT(source, source, overlaps=2)


def test_native_connection_properties(audio_server):
    real, imag, replacement = pyo.Sig(3), pyo.Sig(4), pyo.Sig(0)
    polar = pyo.CarToPol(real, imag)
    magnitude, angle = polar['mag'], polar['ang']
    main = polar._base_players[0]
    main.input = replacement[0]
    with pytest.raises((TypeError, AttributeError)):
        main.input2 = object()
    with pytest.raises(TypeError):
        del main.input
    inverse = native.IFFT_base(real[0], imag[0], 16)
    inverse.inreal = replacement[0]
    assert inverse.inreal is replacement[0]
    audio_server.start()
    try:
        audio_server.process()
        assert magnitude.get() == 4
        assert angle.get() == pytest.approx(math.pi / 2)
        magnitude[0].setDiv(2)
        magnitude[0].setSub(.5)
        audio_server.process()
        assert magnitude.get() == 1.5
        assert angle.get() == pytest.approx(math.pi / 2)
    finally:
        audio_server.stop()


def test_private_converter_base(audio_server):
    real, imag = pyo.Sig(3), pyo.Sig(4)
    component = native.CarToPol_base(real[0], imag[0], 0).play()
    del real, imag
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert component._getStream().getValue() == 5
    finally:
        audio_server.stop()


def test_view_delay_duration_and_stopped_producer(audio_server):
    real, imag = pyo.Sig(3), pyo.Sig(4)
    polar = pyo.CarToPol(real, imag)
    magnitude, angle = polar['mag'], polar['ang']
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    magnitude.stop()
    magnitude.play(delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        audio_server.process()
        assert magnitude.get() == 0
        assert angle.get() == pytest.approx(math.atan2(4, 3))
        audio_server.process()
        assert magnitude.get() == 0
        audio_server.process()
        assert magnitude.get() == 5
        for _ in range(4):
            audio_server.process()
        assert not magnitude.isPlaying()
        assert angle.isPlaying()
        polar._base_players[0].stop()
        real.value, imag.value = 0, -2
        audio_server.process()
        # Processing-only producers retain their last raw block when stopped.
        assert angle.get() == pytest.approx(math.atan2(4, 3))
    finally:
        audio_server.stop()


def test_detached_stream_wrappers(audio_server):
    source = pyo.Sig(1)
    main = native.FFTMain_base(source[0], 16)
    component = native.FFT_base(main, 0)
    producer_stream = main._getStream()
    component_stream = component._getStream()
    del main
    gc.collect()
    assert component.server is source[0].server
    del component
    gc.collect()
    for stream in (producer_stream, component_stream):
        assert not stream.isPlaying()
        with pytest.raises(RuntimeError):
            stream.getValue()


def test_resize_window_and_invalid_rollback(audio_server):
    source = pyo.Sine(3000)
    fft = pyo.FFT(source, size=16, overlaps=2)
    real, imag = fft['real'], fft['imag']
    inverse = pyo.IFFT(real, imag, size=16, overlaps=2)
    audio_server.start()
    try:
        audio_server.process()
        for processor in (fft, inverse):
            with pytest.raises(ValueError):
                processor.setSize([32, 3])
            assert processor.size == 16
            with pytest.raises(ValueError):
                processor.setWinType(2**40)
            assert processor.wintype == 2
            processor.setSize(32)
            processor.setWinType(0)
            assert processor.size == 32 and processor.wintype == 0
        for _ in range(4):
            audio_server.process()
        assert all(math.isfinite(x) for x in inverse.get(all=True))
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2])
def test_effective_configuration_snapshot(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    real, imag = pyo.Sig(3), pyo.Sig(4)
    polar = pyo.CarToPol(real, imag)
    fft = pyo.FFT(real, size=16, overlaps=1)
    bins = fft['bin']
    audio_server.endResamplingBlock()
    audio_server.start()
    try:
        audio_server.process()
        assert polar.get('mag') == 5
        assert polar.get('ang') == pytest.approx(math.atan2(4, 3))
        assert 0 <= bins.get() < 16
    finally:
        audio_server.stop()


@pytest.mark.parametrize('producer_name,view_name', [
    ('CarToPolMain_base', 'CarToPol_base'),
    ('PolToCarMain_base', 'PolToCar_base'),
])
def test_converter_producer_connections_and_cleanup(audio_server, producer_name, view_name):
    producer_type = getattr(native, producer_name)
    view_type = getattr(native, view_name)
    first, second, replacement = pyo.Sig(3), pyo.Sig(0), pyo.Sig(4)
    initial_streams = audio_server.getNumberOfStreams()
    with pytest.raises((AttributeError, TypeError)):
        producer_type(first[0], object())
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial_streams
    producer = producer_type(first[0], second[0]).play()
    output0 = view_type(first[0], second[0], 0, producer=producer).play()
    output1 = view_type(first[0], second[0], 1, producer=producer).play()
    assert output0.input is first[0] and output1.input2 is second[0]
    output1.input2 = replacement[0]
    assert producer.input2 is replacement[0]
    with pytest.raises((AttributeError, TypeError)):
        output0.input = object()
    assert producer.input is first[0]
    audio_server.start()
    try:
        audio_server.process()
        expected = (5, math.atan2(4, 3)) if producer_name == 'CarToPolMain_base' else (
            3 * math.cos(4), 3 * math.sin(4))
        assert output0._getStream().getValue() == pytest.approx(expected[0])
        assert output1._getStream().getValue() == pytest.approx(expected[1])
        producer.stop()
        assert not producer._getStream().isPlaying()
    finally:
        audio_server.stop()
    # Retained producer/view cycles must unregister every owned stream on collection.
    producer.input = output0
    del output0, output1, producer
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial_streams


def test_fft_producer_source_replacement(audio_server):
    source, silence = pyo.Sig(1), pyo.Sig(0)
    producer = native.FFTMain_base(source[0], size=16, wintype=0).play()
    real = native.FFT_base(producer, 0).play()
    table = pyo.DataTable(audio_server.getBufferSize())
    recorder = pyo.TableRec(pyo.Dummy([real]), table, fadetime=0).play()
    audio_server.start()
    try:
        for _ in range(2):
            audio_server.process()
        assert max(table.getTable()) == 1
        real.input = silence[0]
        assert producer.input is silence[0]
        with pytest.raises((AttributeError, TypeError)):
            producer.input = object()
        assert producer.input is silence[0]
        for _ in range(2):
            audio_server.process()
        recorder.play()
        audio_server.process()
        assert max(table.getTable()) == 0
    finally:
        audio_server.stop()
