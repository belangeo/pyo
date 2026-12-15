"""Direct convolution/FIR numerical, table ownership and native adapter regressions."""
import gc
import math
import subprocess
import sys

import pytest
import pyo

PARAMETERS = {'Convolve': [], 'IRWinSinc': ['freq', 'bandwidth'], 'IRAverage': [],
              'IRPulse': ['freq', 'bandwidth'], 'IRFM': ['carrier', 'ratio', 'index']}


def make_object(name, source, table=None, **kwargs):
    constructor = getattr(pyo, name + '_base')
    return constructor(source, table[0], 16, **kwargs) if name == 'Convolve' else constructor(source, order=16, **kwargs)


@pytest.mark.parametrize('name', PARAMETERS)
def test_properties_and_failed_updates(audio_server, name):
    source = pyo.Sig(.25)
    table = pyo.DataTable(4, init=[1, .3, -.2, .1])
    obj = make_object(name, source[0], table)
    for parameter in PARAMETERS[name]:
        value = 1000 if parameter in ['freq', 'carrier', 'bandwidth'] else .5
        method = getattr(obj, 'set' + parameter.capitalize())
        method(value)
        assert getattr(obj, parameter) == value
        control = pyo.Sig(value)
        setattr(obj, parameter, control[0])
        for invalid in [None, object()]:
            with pytest.raises((TypeError, AttributeError, ValueError)):
                method(invalid)
            assert getattr(obj, parameter) is control[0]
        with pytest.raises(TypeError):
            delattr(obj, parameter)
    for invalid in [None, object(), obj]:
        with pytest.raises((TypeError, AttributeError, ValueError)):
            obj.input = invalid
        assert obj.input is source[0]
    replacement = pyo.Sig(-.25)
    obj.input = replacement[0]
    assert obj.input is replacement[0]
    obj.mul = 2
    obj.add = .1
    assert obj.mul == 2 and obj.add == .1
    obj.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(obj._getStream().getValue())


@pytest.mark.parametrize('name', PARAMETERS)
def test_source_cycle_and_detachment(audio_server, name):
    before = audio_server.getNumberOfStreams()
    source = pyo.Sig(.25)
    table = pyo.DataTable(4)
    obj = make_object(name, source[0], table)
    stream = obj._getStream()
    source[0].setMul(obj)
    del source, obj, table
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name', PARAMETERS)
def test_failed_construction_does_not_register(audio_server, name):
    table = pyo.DataTable(4)
    before = audio_server.getNumberOfStreams()
    for invalid in [None, object(), 1]:
        with pytest.raises((TypeError, AttributeError)):
            make_object(name, invalid, table)
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('name', ['IRWinSinc', 'IRAverage', 'IRPulse', 'IRFM'])
@pytest.mark.parametrize('order', [0, -1, 2**31 - 1])
def test_invalid_orders(audio_server, name, order):
    source = pyo.Sig(.25)
    before = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        getattr(pyo, name + '_base')(source[0], order=order)
    assert audio_server.getNumberOfStreams() == before


def test_table_replacement_and_owner_lifetime(audio_server):
    source = pyo.Sig(.25)
    table = pyo.DataTable(4, init=[1, .3, -.2, .1])
    obj = pyo.Convolve_base(source[0], table[0], 16)
    descriptor = obj.getTable()
    for invalid in [None, object(), source[0]]:
        with pytest.raises((AttributeError, TypeError)):
            obj.setTable(invalid)
        assert obj.getTable() is descriptor
    replacement = pyo.DataTable(2, init=[1, .5])
    obj.setTable(replacement[0])
    assert obj.getTable() is replacement[0].getTableStream()
    del replacement, table, descriptor
    gc.collect()
    obj.play()
    audio_server.start()
    for _ in range(3):
        audio_server.process()
    assert obj._getStream().getValue() == pytest.approx(.375)


def test_live_table_edits_and_delay(audio_server):
    source = pyo.Sig(1)
    table = pyo.DataTable(1, init=[1])
    obj = pyo.Convolve_base(source[0], table[0], 3)
    obj.play()
    audio_server.start()
    audio_server.process()
    audio_server.process()
    assert obj._getStream().getValue() == 1
    table.put(.5, 0)
    audio_server.process()
    assert obj._getStream().getValue() == .5
    with pytest.raises(ValueError):
        pyo.Convolve_base(source[0], table[0], 0)


def test_pulse_nonfinite_control_recovery(audio_server):
    source = pyo.Sig(.25)
    control = pyo.Sig(math.nan)
    obj = pyo.IRPulse_base(source[0], freq=control[0], order=32)
    obj.play()
    audio_server.start()
    audio_server.process()
    assert obj._getStream().getValue() == 0
    control.value = 1000
    for _ in range(3):
        audio_server.process()
    assert math.isfinite(obj._getStream().getValue())
    with pytest.raises(ValueError):
        obj.setFreq(math.nan)
    assert obj.freq is control[0]


@pytest.mark.parametrize('name', PARAMETERS)
@pytest.mark.parametrize('factor', [2, -2])
def test_schedule_and_snapshot(audio_server, name, factor):
    table = pyo.DataTable(4, init=[1, .3, -.2, .1])
    audio_server.beginResamplingBlock(factor)
    try:
        source = pyo.Sine_base(440)
        obj = make_object(name, source, table)
    finally:
        audio_server.endResamplingBlock()
    block = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.play(dur=block, delay=block)
    audio_server.start()
    for _ in range(4):
        audio_server.process()
    assert not obj._getStream().isPlaying() and obj._getStream().getValue() == 0
    obj.out(0)
    audio_server.process()
    assert obj._getStream().isPlaying()
    if factor == 2:
        short = pyo.Sine_base(111)
        with pytest.raises((TypeError, ValueError)):
            obj.input = short
        assert obj.input is source


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_fir_facades_and_legacy_consumers(module):
    program = r'''
import importlib, math, sys
p = importlib.import_module(sys.argv[1])
s = p.Server(sr=8000, buffersize=17, audio='manual').boot()
source = p.Sine([440, 660], mul=.4)
table = p.DataTable(4, init=[1, .3, -.2, .1])
objects = [p.Convolve(source, table, 8), p.IRWinSinc(source, order=32),
           p.IRAverage(source, order=16), p.IRPulse(source, order=32), p.IRFM(source, order=32)]
legacy = [p.Tone(obj, freq=1000) for obj in objects]
views = [p.Sin(obj * .7 + .1) for obj in objects]
s.start()
for block in range(30):
    if block == 10:
        objects[1].setFreq(1700)
        objects[1].setType(2)
        objects[3].setBw(1500)
        objects[4].setIndex(2)
        objects[0].setTable(p.DataTable(2, init=[.3, .4]))
    s.process()
assert all(math.isfinite(value) for obj in objects + legacy + views for value in obj.get(all=True))
assert all(len(obj) == 2 for obj in objects)
s.shutdown()
'''
    run = subprocess.run([sys.executable, '-c', program, module],
                         capture_output=True, text=True, timeout=60)
    assert run.returncode == 0, run.stdout + run.stderr
