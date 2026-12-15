"""Hilbert behavior, retained sources, component views and native scheduling."""
import gc
import math

import pytest
import pyo


def test_checked_input_updates_and_readonly_identities(audio_server):
    source, control = pyo.Sig(.2), pyo.Sig(.3)
    producer = pyo.HilbertMain_base(source[0])
    assert producer.input is source[0]
    producer.setInput(control[0])
    assert producer.input is control[0]
    producer.input = source[0]
    with pytest.raises((TypeError, AttributeError)):
        producer.input = object()
    assert producer.input is source[0]
    with pytest.raises(TypeError):
        del producer.input
    view = pyo.Hilbert_base(producer, 0)
    for obj in (producer, view):
        for identity in ('server', 'stream'):
            with pytest.raises((AttributeError, TypeError)):
                setattr(obj, identity, None)


@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_view_controls_and_transactional_replacement(audio_server, parameter):
    source, control = pyo.Sig(.2), pyo.Sig(.3)
    producer = pyo.HilbertMain_base(source[0])
    view = pyo.Hilbert_base(producer, 1)
    setattr(view, parameter, control[0])
    assert getattr(view, parameter) is control[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(view, parameter, object())
    assert getattr(view, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(view, parameter)
    setattr(view, parameter, 1.23456789123)
    assert getattr(view, parameter) == 1.23456789123


@pytest.mark.parametrize('component', [-1, 2, 2**30, 2**40])
def test_invalid_component_leaves_registry_unchanged(audio_server, component):
    source = pyo.Sig(.2)
    producer = pyo.HilbertMain_base(source[0])
    count = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, OverflowError)):
        pyo.Hilbert_base(producer, component)
    with pytest.raises(TypeError):
        pyo.Hilbert_base(object(), 0)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_view_retains_producer_and_input_owner(audio_server):
    source = pyo.Sine(217)
    producer = pyo.HilbertMain_base(source[0]).play()
    view = pyo.Hilbert_base(producer, 0).play()
    stream = producer._getStream()
    del source, producer
    gc.collect()
    assert stream.isPlaying()
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        assert math.isfinite(view._getStream().getValue())
        assert view._getStream().getValue() != 0
    finally:
        audio_server.stop()
    del view
    gc.collect()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('cycle', ['input', 'mul', 'add'])
def test_producer_view_cycles_detach_all_streams(audio_server, cycle):
    source = pyo.Sig(.2)
    initial = audio_server.getNumberOfStreams()
    producer = pyo.HilbertMain_base(source[0])
    view = pyo.Hilbert_base(producer, 0)
    producer_stream, view_stream = producer._getStream(), view._getStream()
    if cycle == 'input':
        producer.input = view
    else:
        setattr(view, cycle, view)
    del producer, view
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    for stream in (producer_stream, view_stream):
        with pytest.raises(RuntimeError):
            stream.getValue()


def test_producer_and_components_have_independent_scheduling(audio_server):
    source = pyo.Sine(173)
    producer = pyo.HilbertMain_base(source[0]).play()
    real = pyo.Hilbert_base(producer, 0).play()
    imag = pyo.Hilbert_base(producer, 1).play()
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        previous = real._getStream().getValue(), imag._getStream().getValue()
        producer.stop()
        for _ in range(3):
            audio_server.process()
        assert (real._getStream().getValue(), imag._getStream().getValue()) == previous
        real.stop()
        producer.play()
        audio_server.process()
        assert real._getStream().getValue() == 0
        assert imag._getStream().getValue() != previous[1]
        real.play()
        audio_server.process()
        assert real._getStream().getValue() != 0
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2])
def test_snapshot_and_views_created_after_resampling_block(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    source = pyo.Sine(219)
    producer = pyo.HilbertMain_base(source[0]).play()
    facade = pyo.Hilbert(source, mul=[.7, .8], add=.01)
    audio_server.endResamplingBlock()
    real, imag = pyo.Hilbert_base(producer, 0).play(), pyo.Hilbert_base(producer, 1).play()
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        assert math.isfinite(real._getStream().getValue())
        assert math.isfinite(imag._getStream().getValue())
        assert all(math.isfinite(value) for value in facade.get('real', all=True))
        assert all(math.isfinite(value) for value in facade.get('imag', all=True))
        facade.stop()
        audio_server.process()
        assert facade.get('real') == 0
        facade.play()
        audio_server.process()
        assert math.isfinite(facade.get('imag'))
    finally:
        audio_server.stop()


def test_mismatched_and_detached_sources(audio_server):
    source = pyo.Sig(.2)
    producer = pyo.HilbertMain_base(source[0])
    view = pyo.Hilbert_base(producer, 0)
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for obj, parameter in ((producer, 'input'), (view, 'mul'), (view, 'add')):
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short[0])
    provider = pyo.Sine_base()
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    for obj, parameter in ((producer, 'input'), (view, 'mul'), (view, 'add')):
        with pytest.raises((TypeError, RuntimeError)):
            setattr(obj, parameter, Detached())


def test_invalid_connections_leave_no_registered_stream(audio_server):
    source = pyo.Sig(.2)
    producer = pyo.HilbertMain_base(source[0])
    count = audio_server.getNumberOfStreams()
    for create in (lambda: pyo.HilbertMain_base(object()),
                   lambda: pyo.Hilbert_base(producer, 0, mul=object()),
                   lambda: pyo.Hilbert_base(producer, 1, add=object())):
        with pytest.raises((TypeError, AttributeError)):
            create()
        gc.collect()
        assert audio_server.getNumberOfStreams() == count
