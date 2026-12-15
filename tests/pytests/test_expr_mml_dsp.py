"""Host interpreters using native storage, views, scheduling, arithmetic and ownership."""
import gc
import math

import pytest
import pyo


VIEWS = ['MML', 'MMLFreqStream', 'MMLAmpStream', 'MMLDurStream', 'MMLEndStream',
         'MMLXStream', 'MMLYStream', 'MMLZStream']


def expr(source, outputs=1):
    return pyo.Exprer_base([source[0]], '(* $x[0] 1)', outputs, .2)


@pytest.mark.parametrize('name', VIEWS + ['Expr'])
def test_checked_view_constructor_and_owner_retention(audio_server, name):
    source = pyo.Sig(.4)
    if name == 'Expr':
        producer = expr(source)
    else:
        producer = pyo.MMLMain_base(loop=True, poly=2)
        producer.setSequence(['t240', 'o4', 'c5', 'd5'])
    factory = getattr(pyo, name + '_base')
    for channel in [-1, 2, 1000]:
        with pytest.raises((TypeError, ValueError)):
            factory(producer, channel)
    with pytest.raises(TypeError):
        factory(source[0], 0)
    view = factory(producer, 0).play()
    producer.play()
    del producer
    gc.collect()
    audio_server.start()
    audio_server.process()
    value = view._getStream().getValue()
    assert math.isfinite(value)
    if name == 'Expr':
        assert value == pytest.approx(.4)
    elif name in ['MMLFreqStream', 'MMLAmpStream', 'MMLDurStream']:
        assert value > 0


@pytest.mark.parametrize('name', VIEWS + ['Expr'])
@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_checked_native_arithmetic_and_cycles(audio_server, name, parameter):
    source, control = pyo.Sig(.4), pyo.Sig(.2)
    producer = expr(source) if name == 'Expr' else pyo.MMLMain_base(poly=2)
    initial = audio_server.getNumberOfStreams()
    view = getattr(pyo, name + '_base')(producer, 0)
    setattr(view, parameter, control[0])
    assert getattr(view, parameter) is control[0]
    with pytest.raises((TypeError, ValueError, AttributeError)):
        setattr(view, parameter, object())
    assert getattr(view, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(view, parameter)
    setattr(view, parameter, view)
    stream = view._getStream()
    del view
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_prepared_expression_input_bank(audio_server):
    source, replacement = pyo.Sig(.25), pyo.Sig(.75)
    calls = []

    class Provider:
        def _getStream(self):
            calls.append(1)
            return source[0]._getStream()

    provider = Provider()
    inputs = [provider]
    producer = pyo.Exprer_base(inputs, '(* $x[0] 1)', 1).play()
    view = pyo.Expr_base(producer, 0).play()
    count = len(calls)
    inputs.clear()
    producer.input.clear()
    audio_server.start()
    for _ in range(3):
        audio_server.process()
    assert len(calls) == count
    assert view._getStream().getValue() == pytest.approx(.25)
    for invalid in [[], [object()], [source[0], replacement[0]]]:
        with pytest.raises((TypeError, ValueError, AttributeError)):
            producer.input = invalid
    producer.input = [replacement[0]]
    del replacement
    gc.collect()
    audio_server.process()
    assert view._getStream().getValue() == pytest.approx(.75)


@pytest.mark.parametrize('name', ['Exprer', 'MMLMain'])
def test_invalid_dimensions_and_identity_properties(audio_server, name):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    if name == 'Exprer':
        for inputs in [[], [object()], [source[0], object()]]:
            with pytest.raises((ValueError, TypeError, AttributeError)):
                pyo.Exprer_base(inputs, '(* $x[0] 1)', 1)
        with pytest.raises(ValueError):
            pyo.Exprer_base([source[0]], '(* $x[0] 1)', 2147483647)
        obj = expr(source)
    else:
        for poly in [0, -1, 2147483647]:
            with pytest.raises(ValueError):
                pyo.MMLMain_base(poly=poly)
        obj = pyo.MMLMain_base()
    for field in ['server', 'stream']:
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, field, None)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_mml_sequence_setters_preserve_old_list_on_failure(audio_server):
    obj = pyo.MMLMain_base(poly=1)
    sequence = ['t240', 'o4', 'c5']
    obj.sequence = sequence
    for invalid in [object(), [object()], [1]]:
        for method in [obj.setSequence, obj.setPending, obj.update]:
            with pytest.raises(TypeError):
                method(invalid)
        assert obj.sequence is sequence
    with pytest.raises(TypeError):
        del obj.sequence
    obj.play()
    audio_server.start()
    audio_server.process()


@pytest.mark.parametrize('name', VIEWS + ['Expr'])
def test_view_configuration_rejects_short_producer(audio_server, name):
    audio_server.beginResamplingBlock(-2)
    source = pyo.Sig(.3)
    producer = expr(source) if name == 'Expr' else pyo.MMLMain_base(poly=1)
    audio_server.endResamplingBlock()
    count = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, TypeError)):
        getattr(pyo, name + '_base')(producer, 0)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_expression_producer_view_cycle_unregisters_both(audio_server):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    producer = expr(source)
    view = pyo.Expr_base(producer, 0)
    producer.input = [view]
    producer_stream, view_stream = producer._getStream(), view._getStream()
    del producer, view
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
    for stream in [producer_stream, view_stream]:
        with pytest.raises(RuntimeError):
            stream.getValue()


def test_empty_interpreter_states_and_initial_output(audio_server):
    source = pyo.Sig(.2)
    producer = pyo.Exprer_base([source[0]], '', 2, .125).play()
    first = pyo.Expr_base(producer, 0).play()
    second = pyo.Expr_base(producer, 1).play()
    mml = pyo.MMLMain_base().play()
    view = pyo.MMLFreqStream_base(mml).play()
    audio_server.start()
    for _ in range(3):
        audio_server.process()
    assert first._getStream().getValue() == pytest.approx(.125)
    assert second._getStream().getValue() == pytest.approx(.125)
    assert view._getStream().getValue() == 0
