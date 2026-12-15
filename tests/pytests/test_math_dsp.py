"""Arithmetic-module behavior and native adapter regressions."""
import gc
import math
import subprocess
import sys

import pytest
import pyo

UNARY = ("Sin", "Cos", "Tan", "Abs", "Sqrt", "Log", "Log2", "Log10", "Floor", "Ceil", "Round", "Tanh", "Exp")
BINARY = {"Pow": ("base", "exponent"), "Atan2": ("b", "a"), "Div": ("a", "b"), "Sub": ("a", "b")}
ALL = UNARY + tuple(BINARY)


def make_object(name, source, **kwargs):
    constructor = getattr(pyo, "M_" + name + "_base")
    return constructor(source, 0.5, **kwargs) if name in BINARY else constructor(source, **kwargs)


@pytest.mark.parametrize("name", ALL)
def test_native_math_arithmetic_and_detachment(audio_server, name):
    source = pyo.Sig(0.25)
    before = audio_server.getNumberOfStreams()
    obj = make_object(name, source[0])
    stream = obj._getStream()
    control = pyo.Sig(0.3)
    obj.mul = 2
    obj.add = 0.1
    assert obj.mul == 2 and obj.add == pytest.approx(0.1)
    for method, property_name in (("setMul", "mul"), ("setDiv", "mul"),
                                  ("setAdd", "add"), ("setSub", "add")):
        getattr(obj, method)(control[0])
        assert getattr(obj, property_name) is control[0]
    obj.play()
    audio_server.start()
    audio_server.process()
    assert stream.isPlaying() and math.isfinite(stream.getValue())
    del obj
    gc.collect()
    assert not stream.isPlaying()
    assert audio_server.getNumberOfStreams() == before + 1
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize("name", UNARY)
def test_unary_input_replacement_is_transactional(audio_server, name):
    source = pyo.Sig(0.2)
    replacement = pyo.Sig(0.7)
    obj = make_object(name, source[0])
    obj.input = replacement[0]
    assert obj.input is replacement[0]
    for invalid in (None, object(), 1.2, obj):
        with pytest.raises((TypeError, AttributeError, ValueError)):
            obj.input = invalid
        assert obj.input is replacement[0]
    with pytest.raises(TypeError):
        del obj.input
    obj.play()
    audio_server.start()
    audio_server.process()
    reference = make_object(name, replacement[0])
    reference.play()
    audio_server.process()
    assert obj._getStream().getValue() == reference._getStream().getValue()


@pytest.mark.parametrize("name", BINARY)
def test_binary_properties_and_failed_connections(audio_server, name):
    source = pyo.Sig(0.25)
    obj = make_object(name, source[0])
    first, second = BINARY[name]
    assert getattr(obj, first) is source[0]
    assert getattr(obj, second) == 0.5
    for property_name in (first, second):
        method = getattr(obj, "set" + property_name.capitalize())
        method(0.75)
        assert getattr(obj, property_name) == 0.75
        setattr(obj, property_name, source[0])
        assert getattr(obj, property_name) is source[0]
        for invalid in (None, object(), obj):
            with pytest.raises((TypeError, AttributeError, ValueError)):
                method(invalid)
            assert getattr(obj, property_name) is source[0]
        with pytest.raises(TypeError):
            delattr(obj, property_name)
    obj.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(obj._getStream().getValue())


@pytest.mark.parametrize("name", ALL)
def test_math_source_and_arithmetic_cycles_collect(audio_server, name):
    before = audio_server.getNumberOfStreams()
    # Native Sine avoids facade references and exposes whether the consumer retains its source.
    source = pyo.Sine_base(100, mul=0.1, add=0.3)
    obj = make_object(name, source)
    second = make_object(name, source)
    obj.setMul(second)
    second.setAdd(obj)
    stream = obj._getStream()
    del source
    gc.collect()
    obj.play()
    second.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(stream.getValue())
    del obj, second
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    assert not stream.isPlaying()


@pytest.mark.parametrize("name", ALL)
def test_bad_constructor_and_arithmetic_connection_do_not_leak(audio_server, name):
    before = audio_server.getNumberOfStreams()
    constructor = getattr(pyo, "M_" + name + "_base")
    for invalid in (None, object()):
        with pytest.raises((TypeError, AttributeError, ValueError)):
            constructor(invalid)
    if name in UNARY:
        with pytest.raises((TypeError, AttributeError, ValueError)):
            constructor(0.5)
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    source = pyo.Sig(0.25)
    obj = make_object(name, source[0], mul=0.7, add=0.1)
    for method, property_name, old_value in (("setMul", "mul", 0.7), ("setAdd", "add", 0.1)):
        with pytest.raises((TypeError, AttributeError, ValueError)):
            getattr(obj, method)(object())
        assert getattr(obj, property_name) == pytest.approx(old_value)


@pytest.mark.parametrize("name", ALL)
def test_math_duration_delay_stop_and_restart(audio_server, name):
    source = pyo.Sig(0.25)
    obj = make_object(name, source[0])
    stream = obj._getStream()
    block = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.play(dur=block, delay=block)
    audio_server.start()
    for _ in range(4):
        audio_server.process()
    assert not stream.isPlaying() and stream.getValue() == 0
    obj.play()
    audio_server.process()
    assert stream.isPlaying() and math.isfinite(stream.getValue())
    obj.stop()
    assert not stream.isPlaying() and stream.getValue() == 0
    obj.out(0)
    audio_server.process()
    assert stream.isPlaying()


@pytest.mark.parametrize("factor", (2, -2))
@pytest.mark.parametrize("name", ALL)
def test_math_resampling_configuration_and_short_connections(audio_server, factor, name):
    audio_server.beginResamplingBlock(factor)
    source = pyo.Sine_base(123.4, mul=0.1, add=0.3)
    obj = make_object(name, source)
    reference = make_object(name, source)
    obj.play()
    reference.play()
    audio_server.endResamplingBlock()
    audio_server.start()
    audio_server.process()
    assert obj._getStream().getValue() == reference._getStream().getValue()
    if factor == 2:
        short_source = pyo.Sine_base(222)
        if name in UNARY:
            with pytest.raises((TypeError, ValueError)):
                obj.input = short_source
            assert obj.input is source
        else:
            first = BINARY[name][0]
            with pytest.raises((TypeError, ValueError)):
                getattr(obj, "set" + first.capitalize())(short_source)
            assert getattr(obj, first) is source
        with pytest.raises((TypeError, ValueError)):
            obj.setMul(short_source)


@pytest.mark.parametrize("name,value,expected", [
    ("Sqrt", -2.5, 0), ("Sqrt", 0.25, 0.5),
    ("Log", -1, 0), ("Log2", 0, 0), ("Log10", 0.01, -2),
    ("Floor", -1.5, -2), ("Ceil", -1.5, -1),
    ("Round", -1.5, -2), ("Round", -0.5, -1), ("Round", 0.5, 1),
])
def test_math_domain_and_rounding_contract(audio_server, name, value, expected):
    source = pyo.Sig(value)
    obj = make_object(name, source[0])
    obj.play()
    audio_server.start()
    audio_server.process()
    assert obj._getStream().getValue() == pytest.approx(expected)


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_math_facades_and_reverse_arithmetic(module):
    program = r'''
import importlib, math, sys
p = importlib.import_module(sys.argv[1])
s = p.Server(sr=48000, buffersize=17, audio='manual').boot()
source = p.Sig(.25)
expected = {
    'Sin': math.sin(.25), 'Cos': math.cos(.25), 'Tan': math.tan(.25),
    'Abs': .25, 'Sqrt': .5, 'Log': math.log(.25), 'Log2': -2,
    'Log10': math.log10(.25), 'Floor': 0, 'Ceil': 1, 'Round': 0,
    'Tanh': math.tanh(.25), 'Exp': math.exp(.25)
}
objects = [(getattr(p, name)(source), value) for name, value in expected.items()]
objects += [(p.Pow(source, 2), .0625), (p.Atan2(source, .5), math.atan2(.25, .5)),
            (p.Div(source, .5), .5), (p.Sub(source, .5), -.25)]
views = []
legacy = []
for obj, value in objects:
    raw_denominator = value if abs(value) >= 1e-5 else 1e-5
    views.extend([(obj * .5 + .1, value * .5 + .1),
                  (.5 - obj, .5 - value), (.5 / obj, .5 / raw_denominator),
                  (obj ** 2, value ** 2),
                  (obj[0] * .5 + .1, value * .5 + .1),
                  (.5 - obj[0], .5 - value), (.5 / obj[0], .5 / raw_denominator)])
    legacy.append(p.Tone(obj, freq=1000))
s.start()
for _ in range(3):
    s.process()
for obj, value in objects + views:
    actual = obj.get() if hasattr(obj, 'get') else obj._getStream().getValue()
    assert math.isclose(actual, value, rel_tol=2e-6, abs_tol=2e-7), (actual, value)
assert all(math.isfinite(obj.get()) for obj in legacy)
s.shutdown()
'''
    run = subprocess.run([sys.executable, '-c', program, module],
                         capture_output=True, text=True, timeout=60)
    assert run.returncode == 0, run.stdout + run.stderr
