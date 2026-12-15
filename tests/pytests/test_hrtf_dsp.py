"""HRTF preparation/behavior, binaural rendering, checked controls and stereo owner views."""
import gc
import math

import pytest
import pyo


COUNTS = [29,31,37,37,37,37,37,31,29,23,19,13,7,1]
PARAMETERS = {'HRTFSpatter': ['azi', 'ele'], 'Binauraler': ['azi', 'ele', 'azispan', 'elespan']}


def impulses(length=32):
    return [[[[.2 if sample == 4 + ear else .001 for sample in range(length)]
              for _ in range(count)] for count in COUNTS] for ear in range(2)]


def make(name):
    source = pyo.Sine(219, mul=.2)
    data = pyo.HRTFData_base(impulses(), 32)
    args = (source[0], data) if name == 'HRTFSpatter' else (source[0],)
    return getattr(pyo, name + '_base')(*args), source, data


@pytest.mark.parametrize('name,param', [(name, param) for name, params in PARAMETERS.items() for param in params])
def test_native_controls_and_transactional_replacement(audio_server, name, param):
    obj, source, data = make(name)
    control = pyo.Sig(.3)
    setattr(obj, param, control[0])
    assert getattr(obj, param) is control[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(obj, param, object())
    assert getattr(obj, param) is control[0]
    with pytest.raises(TypeError):
        delattr(obj, param)
    setattr(obj, param, 1.23456789123)
    assert getattr(obj, param) == 1.23456789123
    obj.input = control[0]
    assert obj.input is control[0]
    with pytest.raises((TypeError, AttributeError)):
        obj.setInput(object())
    assert obj.input is control[0]
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)


@pytest.mark.parametrize('name', PARAMETERS)
def test_component_views_retain_all_providers(audio_server, name):
    obj, source, data = make(name)
    obj.play()
    view_name = 'HRTF' if name == 'HRTFSpatter' else 'Binaural'
    view = getattr(pyo, view_name + '_base')(obj, 0).play()
    stream = obj._getStream()
    del source, data, obj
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


@pytest.mark.parametrize('name,param', [(name, param) for name, params in PARAMETERS.items()
                                      for param in params + ['input']])
def test_source_and_view_cycles_detach_streams(audio_server, name, param):
    initial = audio_server.getNumberOfStreams()
    obj, source, data = make(name)
    view_name = 'HRTF' if name == 'HRTFSpatter' else 'Binaural'
    view = getattr(pyo, view_name + '_base')(obj, 1)
    stream, view_stream = obj._getStream(), view._getStream()
    setattr(obj, param, view)
    del obj, source, data, view
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    for wrapper in (stream, view_stream):
        with pytest.raises(RuntimeError):
            wrapper.getValue()


@pytest.mark.parametrize('name', PARAMETERS)
def test_checked_view_inputs_and_constructor_cleanup(audio_server, name):
    obj, source, data = make(name)
    view = pyo.HRTF_base if name == 'HRTFSpatter' else pyo.Binaural_base
    count = audio_server.getNumberOfStreams()
    for channel in (-1, 2, 2**30, 2**40):
        with pytest.raises((ValueError, OverflowError)):
            view(obj, channel)
    with pytest.raises(TypeError):
        view(object(), 0)
    other, source2, data2 = make('Binauraler' if name == 'HRTFSpatter' else 'HRTFSpatter')
    with pytest.raises(TypeError):
        view(other, 0)
    del other, source2, data2
    for kwargs in ({'mul': object()}, {'add': object()}):
        with pytest.raises((TypeError, AttributeError)):
            view(obj, 0, **kwargs)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
    for kwargs in ({'input': object()}, {'input': source[0], 'azi': object()},
                   {'input': source[0], 'ele': object()}):
        if name == 'HRTFSpatter':
            kwargs['hrtfdata'] = data
        with pytest.raises((TypeError, AttributeError)):
            getattr(pyo, name + '_base')(**kwargs)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('length', [0, 1, 7, 127, -1, 2**28])
def test_invalid_dataset_lengths(length):
    with pytest.raises((ValueError, OverflowError)):
        pyo.HRTFData_base([], length)


@pytest.mark.parametrize('damage', ['ears', 'rows', 'directions', 'samples', 'number'])
def test_invalid_dataset_shape_and_conversion(damage):
    values = impulses()
    if damage == 'ears':
        values.pop()
    elif damage == 'rows':
        values[0].pop()
    elif damage == 'directions':
        values[0][0].pop()
    elif damage == 'samples':
        values[0][0][0].pop()
    else:
        values[0][0][0][0] = object()
    with pytest.raises((TypeError, ValueError)):
        pyo.HRTFData_base(values, 32)
    gc.collect()


def test_dataset_snapshots_and_longer_impulses(audio_server):
    values = impulses(64)
    data = pyo.HRTFData_base(values, 32)
    # The original reader consumed only the requested prefix of each measurement.
    values[0][0][0][:] = []
    del values
    source = pyo.Sig(.2)
    obj = pyo.HRTFSpatter_base(source[0], data).play()
    view = pyo.HRTF_base(obj, 0).play()
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        assert math.isfinite(view._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2])
@pytest.mark.parametrize('name', PARAMETERS)
def test_effective_configuration_and_component_scheduling(audio_server, factor, name):
    audio_server.beginResamplingBlock(factor)
    obj, source, data = make(name)
    obj.play()
    audio_server.endResamplingBlock()
    view_name = 'HRTF' if name == 'HRTFSpatter' else 'Binaural'
    left = getattr(pyo, view_name + '_base')(obj, 0).play()
    right = getattr(pyo, view_name + '_base')(obj, 1).play()
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        previous = left._getStream().getValue(), right._getStream().getValue()
        obj.stop()
        audio_server.process()
        assert (left._getStream().getValue(), right._getStream().getValue()) == previous
        left.stop()
        obj.play()
        audio_server.process()
        assert left._getStream().getValue() == 0
        assert math.isfinite(right._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('name', PARAMETERS)
def test_mismatched_controls_and_input(audio_server, name):
    obj, source, data = make(name)
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for param in PARAMETERS[name] + ['input']:
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, param, short[0])


def test_missing_and_wrong_dataset_providers(audio_server):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    for args in ((source[0],), (source[0], None), (source[0], object())):
        with pytest.raises(TypeError):
            pyo.HRTFSpatter_base(*args)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('name', PARAMETERS)
@pytest.mark.parametrize('parameter', ['mul', 'add'])
def test_view_properties_and_cycles(audio_server, name, parameter):
    obj, source, data = make(name)
    view_name = 'HRTF' if name == 'HRTFSpatter' else 'Binaural'
    view = getattr(pyo, view_name + '_base')(obj, 0)
    control = pyo.Sig(.3)
    setattr(view, parameter, control[0])
    assert getattr(view, parameter) is control[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(view, parameter, object())
    assert getattr(view, parameter) is control[0]
    stream = view._getStream()
    setattr(view, parameter, view)
    del view
    gc.collect()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name', PARAMETERS)
def test_detached_sources(audio_server, name):
    obj, source, data = make(name)
    provider = pyo.Sine_base()
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    for parameter in PARAMETERS[name] + ['input']:
        with pytest.raises((TypeError, RuntimeError)):
            setattr(obj, parameter, Detached())


def test_reentrant_numeric_conversion_cannot_invalidate_sequence_reads():
    values = impulses()

    class MutatingNumber:
        def __float__(self):
            values[0][0].clear()
            values[1].clear()
            return .2

    values[0][0][0][0] = MutatingNumber()
    with pytest.raises(ValueError):
        pyo.HRTFData_base(values, 32)
