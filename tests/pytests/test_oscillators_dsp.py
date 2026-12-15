"""Oscillator behavior, native controls, table ownership, typed views and scheduling."""
import gc
import math

import pytest
import pyo


FAMILIES = {'FastSine': {'controls': ['freq'],
              'sources': [],
              'tables': [],
              'flags': ['initphase', 'quality'],
              'parent': None},
 'SineLoop': {'controls': ['freq', 'feedback'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'Osc': {'controls': ['freq', 'phase'],
         'sources': [],
         'tables': ['table'],
         'flags': ['interp'],
         'parent': None},
 'OscLoop': {'controls': ['freq', 'feedback'],
             'sources': [],
             'tables': ['table'],
             'flags': [],
             'parent': None},
 'OscTrig': {'controls': ['freq', 'phase'],
             'sources': ['trig'],
             'tables': ['table'],
             'flags': ['interp'],
             'parent': None},
 'Phasor': {'controls': ['freq', 'phase'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'Pointer': {'controls': [], 'sources': ['index'], 'tables': ['table'], 'flags': [], 'parent': None},
 'Pointer2': {'controls': [],
              'sources': ['index'],
              'tables': ['table'],
              'flags': ['interp', 'autosmooth'],
              'parent': None},
 'TableIndex': {'controls': [], 'sources': ['index'], 'tables': ['table'], 'flags': [], 'parent': None},
 'Lookup': {'controls': [], 'sources': ['index'], 'tables': ['table'], 'flags': [], 'parent': None},
 'Pulsar': {'controls': ['freq', 'phase', 'frac'],
            'sources': [],
            'tables': ['table', 'env'],
            'flags': ['interp'],
            'parent': None},
 'Fm': {'controls': ['car', 'ratio', 'index'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'CrossFm': {'controls': ['car', 'ratio', 'ind1', 'ind2'],
             'sources': [],
             'tables': [],
             'flags': [],
             'parent': None},
 'Blit': {'controls': ['freq', 'harms'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'Rossler': {'controls': ['pitch', 'chaos'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'RosslerAlt': {'controls': [], 'sources': [], 'tables': [], 'flags': [], 'parent': 'Rossler'},
 'Lorenz': {'controls': ['pitch', 'chaos'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'LorenzAlt': {'controls': [], 'sources': [], 'tables': [], 'flags': [], 'parent': 'Lorenz'},
 'ChenLee': {'controls': ['pitch', 'chaos'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'ChenLeeAlt': {'controls': [], 'sources': [], 'tables': [], 'flags': [], 'parent': 'ChenLee'},
 'SumOsc': {'controls': ['freq', 'ratio', 'index'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'SuperSaw': {'controls': ['freq', 'detune', 'bal'],
              'sources': [],
              'tables': [],
              'flags': [],
              'parent': None},
 'RCOsc': {'controls': ['freq', 'sharp'], 'sources': [], 'tables': [], 'flags': [], 'parent': None},
 'TableScale': {'controls': [], 'sources': [], 'tables': ['table', 'outtable'], 'flags': [], 'parent': None},
 'TableFill': {'controls': [], 'sources': ['input'], 'tables': ['table'], 'flags': [], 'parent': None},
 'TableScan': {'controls': [], 'sources': [], 'tables': ['table'], 'flags': [], 'parent': None}}

def make(name, **overrides):
    config = FAMILIES[name]
    owners, args = [], {}
    for table in config['tables']:
        owner = pyo.DataTable(19, init=[(i % 7 - 3) / 4 for i in range(19)])
        owners.append(owner)
        args[table] = owner[0]
    for source in config['sources']:
        owner = pyo.Sig(.3)
        owners.append(owner)
        args[source] = owner[0]
    if config['parent']:
        owner = getattr(pyo, config['parent'] + '_base')()
        owners.append(owner)
        args['main' + config['parent']] = owner
    args.update(overrides)
    return getattr(pyo, name + '_base')(**args), owners


PARAMETERS = [(name, parameter) for name, config in FAMILIES.items()
              for parameter in config['controls'] + config['sources'] + ([] if name == 'TableFill' else ['mul', 'add'])]


@pytest.mark.parametrize('name,parameter', PARAMETERS + [('Fm', 'carrier'), ('CrossFm', 'carrier')])
def test_checked_controls_and_transactional_replacement(audio_server, name, parameter):
    obj, owners = make(name)
    control = pyo.Sig(.3)
    setattr(obj, parameter, control[0])
    assert getattr(obj, parameter) is control[0]
    with pytest.raises((TypeError, AttributeError, ValueError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is control[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    if parameter not in FAMILIES[name]['sources']:
        setattr(obj, parameter, 1.23456789123)
        assert getattr(obj, parameter) == 1.23456789123
    for identity in ('server', 'stream'):
        with pytest.raises((AttributeError, TypeError)):
            setattr(obj, identity, None)


@pytest.mark.parametrize('name,parameter', PARAMETERS)
def test_provider_cycles_detach_surviving_wrappers(audio_server, name, parameter):
    initial = audio_server.getNumberOfStreams()
    obj, owners = make(name)
    obj.play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj, owners
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name', FAMILIES)
def test_retained_owners_and_rejected_short_sources(audio_server, name):
    obj, owners = make(name)
    obj.play()
    config = FAMILIES[name]
    controls = []
    for parameter in config['controls']:
        default = getattr(obj, parameter)
        control = pyo.Sig(default)
        controls.append(control)
        setattr(obj, parameter, control[0])
    del owners, controls
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
    finally:
        audio_server.stop()
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    for parameter in config['controls'] + config['sources'] + ([] if name == 'TableFill' else ['mul', 'add']):
        with pytest.raises((TypeError, ValueError)):
            setattr(obj, parameter, short[0])


@pytest.mark.parametrize('name,parameter', [(n, p) for n, c in FAMILIES.items() for p in c['tables']])
def test_checked_table_replacement_and_lifetimes(audio_server, name, parameter):
    obj, owners = make(name)
    obj.play()
    previous = getattr(obj, parameter)
    with pytest.raises((TypeError, AttributeError, ValueError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is previous
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    replacement = pyo.DataTable(29, init=[.4] * 29)
    setattr(obj, parameter, replacement[0])
    assert getattr(obj, parameter) is replacement[0].getTableStream()
    replacement.replace([.2] * 3)
    del replacement, owners
    gc.collect()
    audio_server.start()
    try:
        for _ in range(3):
            audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('name,parameter', [(n, p) for n, c in FAMILIES.items()
                                           for p in c['flags'] if p != 'initphase'])
def test_flags_read_native_state_and_reject_invalid_values(audio_server, name, parameter):
    obj, owners = make(name)
    if parameter == 'autosmooth':
        obj.autosmooth = 0
        assert obj.autosmooth == 0
        obj.autosmooth = 2
        assert obj.autosmooth == 2
        invalid = 2**80
    else:
        setattr(obj, parameter, 1)
        invalid = 5 if parameter == 'interp' else 2
    previous = getattr(obj, parameter)
    with pytest.raises((TypeError, ValueError, OverflowError)):
        setattr(obj, parameter, invalid)
    assert getattr(obj, parameter) == previous
    with pytest.raises(TypeError):
        delattr(obj, parameter)


@pytest.mark.parametrize('name', ['Rossler', 'Lorenz', 'ChenLee'])
def test_typed_alternate_views_retain_producer_and_configuration(audio_server, name):
    parent = getattr(pyo, name + '_base')()
    constructor = getattr(pyo, name + 'Alt_base')
    with pytest.raises(TypeError):
        constructor(pyo.Sig(.3)[0])
    with pytest.raises(TypeError):
        constructor(object())
    audio_server.beginResamplingBlock(2)
    try:
        with pytest.raises(ValueError):
            constructor(parent)
    finally:
        audio_server.endResamplingBlock()
    view = constructor(parent).play()
    del parent
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(view._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('name', FAMILIES)
@pytest.mark.parametrize('factor', [2, -2])
def test_effective_configuration_and_stop_restart(audio_server, name, factor):
    audio_server.beginResamplingBlock(factor)
    obj, owners = make(name)
    obj.play()
    audio_server.endResamplingBlock()
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(obj._getStream().getValue())
        obj.stop()
        audio_server.process()
        assert not obj._getStream().isPlaying()
        obj.play()
        audio_server.process()
        assert obj._getStream().isPlaying()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('name', FAMILIES)
def test_failed_constructors_leave_no_streams(audio_server, name):
    config = FAMILIES[name]
    parameter = (config['controls'] + config['sources'] + config['tables'] +
                 (['main' + config['parent']] if config['parent'] else ['mul']))[0]
    if parameter == 'car':
        parameter = 'carrier'
    initial = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, AttributeError, ValueError)):
        make(name, **{parameter: object()})
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial


@pytest.mark.parametrize('name', ['Osc', 'OscTrig', 'Pointer2', 'Pulsar'])
@pytest.mark.parametrize('invalid', [-1, 5, [2, 5], []])
def test_facade_interpolation_validation_is_atomic(audio_server, name, invalid):
    table, index = pyo.HarmTable(), pyo.Sig(.3)
    args = {'table': table, 'mul': [.2, .3]}
    if name == 'OscTrig':
        args['trig'] = index
    if name == 'Pointer2':
        args['index'] = index
    if name == 'Pulsar':
        args['env'] = table
    constructor = getattr(pyo, name)
    obj = constructor(**args)
    previous = obj.interp
    settings = [base.interp for base in obj.getBaseObjects()]
    with pytest.raises(ValueError):
        obj.setInterp(invalid)
    assert obj.interp == previous
    assert [base.interp for base in obj.getBaseObjects()] == settings
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        constructor(**args, interp=invalid)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('invalid', [-1, 2, [0, 2], []])
def test_fast_sine_quality_validation_and_constructor_clamps(audio_server, invalid):
    obj = pyo.FastSine(quality=[0, 1])
    with pytest.raises(ValueError):
        obj.setQuality(invalid)
    assert obj.quality == [0, 1]
    assert [base.quality for base in obj.getBaseObjects()] == [0, 1]
    for value, expected in [(-3, 0), (3, 1)]:
        base = pyo.FastSine_base(initphase=value, quality=value)
        assert base.quality == expected
        assert base.initphase == expected


@pytest.mark.parametrize('name', ['Rossler', 'Lorenz', 'ChenLee'])
def test_chaotic_stereo_facade_and_expansion(audio_server, name):
    obj = getattr(pyo, name)(pitch=[.2, .25], stereo=True, mul=.1)
    assert len(obj.getBaseObjects()) == 4
    audio_server.start()
    try:
        audio_server.process()
        assert all(math.isfinite(value) for value in obj.get(all=True))
    finally:
        audio_server.stop()
