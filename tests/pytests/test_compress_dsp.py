"""Dynamics behavior, checked adapters and ownership regressions."""
import gc
import math
import subprocess
import sys

import pytest
import pyo

PARAMETERS = {'Compress': ['thresh', 'ratio', 'risetime', 'falltime'],
              'Gate': ['thresh', 'risetime', 'falltime'], 'Balance': ['freq'],
              'Expand': ['downthresh', 'upthresh', 'ratio', 'risetime', 'falltime']}
METHODS = {'risetime': 'RiseTime', 'falltime': 'FallTime', 'upthresh': 'UpThresh',
           'downthresh': 'DownThresh', 'thresh': 'Thresh', 'ratio': 'Ratio', 'freq': 'Freq'}


def make_object(name, source, **kwargs):
    constructor = getattr(pyo, name + '_base')
    return constructor(source, source, **kwargs) if name == 'Balance' else constructor(source, **kwargs)


@pytest.mark.parametrize('name', PARAMETERS)
def test_native_properties_and_failed_edits(audio_server, name):
    source = pyo.Sig(.25)
    obj = make_object(name, source[0])
    control = pyo.Sig(.1)
    for parameter in PARAMETERS[name]:
        method = getattr(obj, 'set' + METHODS[parameter])
        method(.4)
        assert getattr(obj, parameter) == .4
        setattr(obj, parameter, control[0])
        assert getattr(obj, parameter) is control[0]
        for invalid in [None, object()]:
            with pytest.raises((TypeError, ValueError, AttributeError)):
                method(invalid)
            assert getattr(obj, parameter) is control[0]
        with pytest.raises(TypeError):
            delattr(obj, parameter)
    for parameter in ['input'] + (['input2'] if name == 'Balance' else []):
        setattr(obj, parameter, control[0])
        for invalid in [None, object(), obj]:
            with pytest.raises((TypeError, ValueError, AttributeError)):
                setattr(obj, parameter, invalid)
            assert getattr(obj, parameter) is control[0]
    obj.mul = 2
    obj.add = .1
    assert obj.mul == 2 and obj.add == .1
    for method, parameter in [('setMul', 'mul'), ('setDiv', 'mul'), ('setAdd', 'add'), ('setSub', 'add')]:
        getattr(obj, method)(control[0])
        assert getattr(obj, parameter) is control[0]
    obj.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(obj._getStream().getValue())


@pytest.mark.parametrize('name', PARAMETERS)
def test_source_ownership_and_surviving_stream(audio_server, name):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sine_base(440)
    obj = make_object(name, source)
    stream = obj._getStream()
    del source
    gc.collect()
    obj.play()
    audio_server.start()
    audio_server.process()
    assert stream.isPlaying()
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name', PARAMETERS)
def test_cycles_collect(audio_server, name):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sig(.25)
    obj = make_object(name, source[0])
    source[0].setMul(obj)
    del source, obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('name', PARAMETERS)
def test_bad_construction_does_not_register(audio_server, name):
    before = audio_server.getNumberOfStreams()
    for invalid in [None, object(), 1]:
        with pytest.raises((TypeError, AttributeError)):
            make_object(name, invalid)
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('name', ['Compress', 'Gate', 'Expand'])
@pytest.mark.parametrize('lookahead', [-1, 26, math.nan, math.inf, -math.inf])
def test_invalid_lookahead_preserves_running_state(audio_server, name, lookahead):
    source = pyo.Sine(440)
    before = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        make_object(name, source[0], lookahead=lookahead)
    assert audio_server.getNumberOfStreams() == before
    obj = make_object(name, source[0], lookahead=1.3)
    reference = make_object(name, source[0], lookahead=1.3)
    obj.play()
    reference.play()
    with pytest.raises(ValueError):
        obj.setLookAhead(lookahead)
    audio_server.start()
    for _ in range(5):
        audio_server.process()
        assert obj._getStream().getValue() == reference._getStream().getValue()


@pytest.mark.parametrize('name', PARAMETERS)
@pytest.mark.parametrize('factor', [2, -2])
def test_scheduling_and_resampling_snapshot(audio_server, name, factor):
    audio_server.beginResamplingBlock(factor)
    try:
        source = pyo.Sine_base(440)
        obj = make_object(name, source)
    finally:
        audio_server.endResamplingBlock()
    duration = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.play(dur=duration, delay=duration)
    audio_server.start()
    for _ in range(4):
        audio_server.process()
    assert not obj._getStream().isPlaying()
    assert obj._getStream().getValue() == 0
    obj.out(0)
    audio_server.process()
    assert obj._getStream().isPlaying()
    obj.stop()
    assert not obj._getStream().isPlaying()
    if factor == 2:
        short = pyo.Sine_base(111)
        with pytest.raises((TypeError, ValueError)):
            obj.input = short
        assert obj.input is source


@pytest.mark.parametrize('knee', [-.1, 1.1, math.nan, math.inf])
def test_knee_validation(audio_server, knee):
    source = pyo.Sig(.25)
    before = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Compress_base(source[0], knee=knee)
    assert audio_server.getNumberOfStreams() == before
    obj = pyo.Compress_base(source[0], knee=.4)
    with pytest.raises(ValueError):
        obj.setKnee(knee)


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_dynamics_facades_and_legacy_consumers(module):
    program = r'''
import importlib, math, sys
p = importlib.import_module(sys.argv[1])
s = p.Server(sr=8000, buffersize=17, audio='manual').boot()
source = p.Sine([440, 660], mul=.4)
reference = p.Sine([110, 220], mul=.2)
objects = [p.Compress(source, lookahead=0, knee=.7), p.Gate(source, lookahead=25),
           p.Expand(source, lookahead=1.3), p.Balance(source, reference)]
legacy = [p.Tone(obj, freq=1000) for obj in objects]
views = [p.Sin(obj * .7 + .1) for obj in objects]
s.start()
for block in range(50):
    if block == 15:
        objects[0].ratio = 3
        objects[0].knee = .2
        objects[1].thresh = -40
        objects[2].downthresh = -70
        objects[3].freq = 15
    s.process()
assert all(math.isfinite(value) for obj in objects + legacy + views for value in obj.get(all=True))
assert all(len(obj) == 2 for obj in objects)
s.shutdown()
'''
    run = subprocess.run([sys.executable, '-c', program, module],
                         capture_output=True, text=True, timeout=60)
    assert run.returncode == 0, run.stdout + run.stderr
