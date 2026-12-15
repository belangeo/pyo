"""Granular behavior, resource/control ownership and checked output views."""
import gc
import math

import pytest
import pyo


PARAMETERS = {
    'Granulator': ['pitch', 'pos', 'dur', 'mul', 'add'],
    'Looper': ['pitch', 'start', 'dur', 'xfade', 'mul', 'add'],
    'Granule': ['dens', 'pitch', 'pos', 'dur', 'mul', 'add'],
    'MainParticle': ['dens', 'pitch', 'pos', 'dur', 'dev', 'pan'],
    'MainParticle2': ['dens', 'pitch', 'pos', 'dur', 'dev', 'pan',
                      'filterfreq', 'filterq', 'filtertype'],
}


def make(name):
    table = pyo.DataTable(4096, init=[math.sin(i * .1) for i in range(4096)])
    env = pyo.HannTable(256)
    args = (table[0],) if name == 'Looper' else (table[0], env[0])
    return getattr(pyo, name + '_base')(*args), table, env


@pytest.mark.parametrize('name,parameter', [(name, param) for name, params in PARAMETERS.items()
                                         for param in params])
def test_controls_and_transactional_replacement(audio_server, name, parameter):
    obj, table, env = make(name)
    source = pyo.Sig(.4)
    setattr(obj, parameter, source[0])
    assert getattr(obj, parameter) is source[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is source[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    setattr(obj, parameter, 1.23456789123)
    assert getattr(obj, parameter) == 1.23456789123
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)


@pytest.mark.parametrize('name', PARAMETERS)
def test_table_resources_and_failed_constructor_cleanup(audio_server, name):
    obj, table, env = make(name)
    replacement = pyo.DataTable(2048)
    obj.setTable(replacement[0])
    assert obj.getTable() is replacement[0].getTableStream()
    with pytest.raises((TypeError, AttributeError)):
        obj.setTable(object())
    assert obj.getTable() is replacement[0].getTableStream()
    if name != 'Looper':
        obj.setEnv(replacement[0])
        assert obj.getEnv() is replacement[0].getTableStream()
    streams = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, AttributeError, ValueError)):
        getattr(pyo, name + '_base')(object(), env[0])
    gc.collect()
    assert audio_server.getNumberOfStreams() == streams
    del table, env, replacement
    gc.collect()
    obj.play()
    audio_server.start()
    try:
        audio_server.process()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('name,parameter', [(name, param) for name, params in PARAMETERS.items()
                                         for param in params])
def test_source_cycles_detach_streams(audio_server, name, parameter):
    initial = audio_server.getNumberOfStreams()
    obj, table, env = make(name)
    stream = obj._getStream()
    if name.startswith('Main'):
        view = getattr(pyo, name.replace('Main', '') + '_base')(obj, 0)
        setattr(obj, parameter, view)
        del view
    else:
        setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name', ['Particle', 'Particle2', 'LooperTimeStream'])
def test_output_views_own_producer_and_validate_inputs(audio_server, name):
    producer_name = 'Looper' if name == 'LooperTimeStream' else 'Main' + name
    producer, table, env = make(producer_name)
    args = (producer,) if name == 'LooperTimeStream' else (producer, 0)
    view = getattr(pyo, name + '_base')(*args).play()
    producer.play()
    stream = producer._getStream()
    del args, producer, table, env
    gc.collect()
    assert stream.isPlaying()
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(view._getStream().getValue())
    finally:
        audio_server.stop()
    with pytest.raises(TypeError):
        getattr(pyo, name + '_base')(*((object(),) if name == 'LooperTimeStream' else (object(), 0)))
    if name != 'LooperTimeStream':
        producer, table, env = make(producer_name)
        for channel in (-1, 1, 2**30):
            with pytest.raises(ValueError):
                getattr(pyo, name + '_base')(producer, channel)


def test_looper_trigger_cycle_and_live_resize(audio_server):
    obj, table, env = make('Looper')
    trigger = pyo.TriggerDummy_base(obj).play()
    time = pyo.LooperTimeStream_base(obj).play()
    obj.pitch = time
    audio_server.start()
    try:
        for size in (17, 2048, 1, 4096):
            table[0].setData([.2] * size)
            audio_server.process()
    finally:
        audio_server.stop()
    stream = obj._getStream()
    del obj, trigger, time
    gc.collect()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_granulator_rejected_preparation_preserves_live_object(audio_server):
    obj, table, env = make('Granulator')
    for value in (0, -1, 2**40):
        with pytest.raises((ValueError, OverflowError)):
            obj.setGrains(value)
    for value in (0, -1, math.inf, math.nan):
        with pytest.raises(ValueError):
            obj.setBaseDur(value)
    obj.setGrains(3)
    obj.setBaseDur(.02)
    obj.play()
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factor', [2, -2])
@pytest.mark.parametrize('name', ['Granulator', 'Looper', 'Granule', 'Particle', 'Particle2'])
def test_facade_configuration_and_live_controls(audio_server, factor, name):
    table, env = pyo.DataTable(4096, init=[.2] * 4096), pyo.HannTable(256)
    audio_server.beginResamplingBlock(factor)
    pitch = pyo.Sig(1)
    kwargs = {'pitch': pitch, 'dur': .005}
    if name == 'Looper':
        obj = pyo.Looper(table, **kwargs)
    else:
        obj = getattr(pyo, name)(table, env, **kwargs)
    audio_server.endResamplingBlock()
    obj.setPitch(.9)
    obj.setDur(.007)
    audio_server.start()
    try:
        for _ in range(5):
            audio_server.process()
        assert math.isfinite(obj.get())
        obj.stop()
        audio_server.process()
        assert obj.get() == 0
        obj.play()
        audio_server.process()
        assert math.isfinite(obj.get())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('name', PARAMETERS)
def test_rejected_short_controls_and_scheduled_stop(audio_server, name):
    obj, table, env = make(name)
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.4)
    audio_server.endResamplingBlock()
    for param in PARAMETERS[name]:
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, param, short[0])
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.play(delay=2 * block_time, dur=2 * block_time)
    audio_server.start()
    try:
        for _ in range(5):
            audio_server.process()
        assert not obj._getStream().isPlaying()
    finally:
        audio_server.stop()
