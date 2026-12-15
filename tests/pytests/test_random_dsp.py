"""Legacy random histories, shared draw order, checked edits and provider lifetimes."""
import gc
import json
import subprocess
import sys

import pytest
import pyo


CONSTRUCTORS = [pyo.Randi_base, pyo.Randh_base, lambda **kw: pyo.Choice_base([1, 2], **kw),
                pyo.RandInt_base, pyo.RandDur_base, pyo.Xnoise_base, pyo.XnoiseMidi_base,
                pyo.XnoiseDur_base, pyo.Urn_base, pyo.LogiMap_base]
CONTROLS = [('Randi', ['min', 'max', 'freq']), ('Randh', ['min', 'max', 'freq']),
            ('Choice', ['freq']), ('RandInt', ['max', 'freq']), ('RandDur', ['min', 'max']),
            ('Xnoise', ['freq', 'x1', 'x2']), ('XnoiseMidi', ['freq', 'x1', 'x2']),
            ('XnoiseDur', ['min', 'max', 'x1', 'x2']), ('Urn', ['freq']),
            ('LogiMap', ['chaos', 'freq'])]
PARAMETERS = [(name, parameter) for name, controls in CONTROLS for parameter in controls + ['mul', 'add']]


def construct(name):
    return getattr(pyo, name + '_base')(*([[1, 2]] if name == 'Choice' else []))


@pytest.mark.parametrize('name,parameter', PARAMETERS)
def test_transactional_properties_and_connections(audio_server, name, parameter):
    obj = construct(name)
    provider = pyo.Sig(.3)
    setattr(obj, parameter, provider[0])
    assert getattr(obj, parameter) is provider[0]
    with pytest.raises((TypeError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is provider[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    for value in ([] if parameter in ['mul', 'add'] else [float('nan'), float('inf'), -float('inf'), 1e300]):
        with pytest.raises((ValueError, OverflowError)):
            setattr(obj, parameter, value)
        assert getattr(obj, parameter) is provider[0]
    setattr(obj, parameter, 1.23456789123)
    assert getattr(obj, parameter) == 1.23456789123
    for identity in ['server', 'stream']:
        with pytest.raises((TypeError, AttributeError)):
            setattr(obj, identity, None)
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.2)
    audio_server.endResamplingBlock()
    with pytest.raises((ValueError, TypeError)):
        setattr(obj, parameter, short[0])
    assert getattr(obj, parameter) == 1.23456789123


@pytest.mark.parametrize('name,parameter', PARAMETERS)
def test_cycles_detach_surviving_stream(audio_server, name, parameter):
    initial = audio_server.getNumberOfStreams()
    obj = construct(name).play()
    stream = obj._getStream()
    setattr(obj, parameter, obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name', ['Xnoise', 'XnoiseMidi', 'XnoiseDur'])
def test_distribution_rejection_and_valid_switches(audio_server, name):
    obj = construct(name).play()
    for value in [-1, 13, 2**70, 1.2, None]:
        with pytest.raises((TypeError, ValueError, OverflowError)):
            obj.setType(value)
    audio_server.start()
    try:
        for distribution in range(13):
            obj.setType(distribution)
            audio_server.process()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('values', [[], (), [object()], [float('nan')], [float('inf')], [1e300]])
def test_choice_rejected_edits_keep_previous_pool(audio_server, values):
    obj = pyo.Choice_base([7], freq=44100).play()
    with pytest.raises((ValueError, TypeError, OverflowError)):
        obj.setChoice(values)
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == 7
    finally:
        audio_server.stop()


def test_choice_snapshot_survives_reentrant_list_mutation(audio_server):
    choices = []

    class Number:
        def __float__(self):
            choices.clear()
            return 7.0

    choices[:] = [Number()]
    obj = pyo.Choice_base([1], freq=44100).play()
    obj.setChoice(choices)
    assert choices == []
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == 7
    finally:
        audio_server.stop()


@pytest.mark.parametrize('maximum', [-1, 0, 1, 2**70, 1.2, None])
def test_urn_invalid_pool_rejected_without_registry_changes(audio_server, maximum):
    initial = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, ValueError, OverflowError)):
        pyo.Urn_base(maximum)
    assert audio_server.getNumberOfStreams() == initial
    obj = pyo.Urn_base(2)
    with pytest.raises((TypeError, ValueError, OverflowError)):
        obj.setMax(maximum)
    obj.setMax(3)


def test_urn_trigger_retains_producer_then_collects_cycle(audio_server):
    initial = audio_server.getNumberOfStreams()
    obj = pyo.Urn_base(3).play()
    trigger = obj._getTriggerStream()
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial + 1
    del trigger
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial


@pytest.mark.parametrize('values', [(1,), (1, 2, 3), ('a', 2), (-2**31, 2**31-1), (2**31-1, 2**31-1)])
def test_midi_range_validation(audio_server, values):
    obj = pyo.XnoiseMidi_base()
    with pytest.raises((TypeError, ValueError, OverflowError)):
        obj.setRange(*values)
    obj.setRange(84, 36)
    for value in [-1, 3, 2**70, None, 1.5]:
        with pytest.raises((TypeError, ValueError, OverflowError)):
            obj.setScale(value)


@pytest.mark.parametrize('constructor', CONSTRUCTORS)
def test_failed_constructor_unwinds(audio_server, constructor):
    initial = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, TypeError, AttributeError)):
        constructor(mul=object())
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial


def test_failed_constructors_preserve_shared_seed_and_type_counters():
    script = '''
import json, sys, pyo as p
s=p.Server(sr=8000,buffersize=7,audio='manual').boot()
s.setGlobalSeed(12345)
noise=p.Noise()
s.start()
results=[]
for name in ['Randi','Randh','Choice','RandInt','RandDur','Xnoise','XnoiseMidi','XnoiseDur','Urn','LogiMap']:
    factory=getattr(p,name+'_base')
    args=([1,2],) if name=='Choice' else ()
    if sys.argv[1]=='fail':
        try: factory(*args,mul=object())
        except (ValueError,TypeError,AttributeError): pass
        else: raise AssertionError(name)
    for block in range(3):
        s.process()
        results.append(noise.get())
    obj=factory(*args).play()
    for block in range(3):
        s.process()
        results.append(obj._getStream().getValue())
s.stop()
s.shutdown()
print(json.dumps(results))
'''
    def run(mode):
        result = subprocess.run([sys.executable, '-c', script, mode], capture_output=True, text=True, timeout=60)
        assert result.returncode == 0, result.stdout + result.stderr
        return json.loads(result.stdout)
    assert run('fail') == run('baseline')
