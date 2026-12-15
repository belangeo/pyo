"""Numerical and lifecycle checks for the extracted renderer/stream/Sine core."""
import gc
import math

import pytest
from pyo.lib import _core as native


def test_registry_validation(audio_server):
    import pyo
    oscillator = pyo.Sine()
    stream = oscillator[0]._getStream()
    count = audio_server.getNumberOfStreams()
    with pytest.raises(TypeError):
        audio_server._server.addStream(object())
    with pytest.raises(ValueError):
        audio_server._server.addStream(stream)
    assert audio_server.getNumberOfStreams() == count
    second = pyo.Sine()
    second_stream = second[0]._getStream()
    audio_server._server.changeStreamPosition(stream, stream)
    assert audio_server.getNumberOfStreams() == count + 1
    assert audio_server.getStreams()[0] == second_stream
    assert audio_server.getStreams()[-1] == stream


def test_duration_calls_object_stop(audio_server):
    import pyo
    stops = []

    class TailSine(native.Sine_base):
        def stop(self, *args, **kwargs):
            stops.append(audio_server.getCurrentTimeInSamples())
            # Keep playing; duration must still clear after calling this hook.

    oscillator = TailSine(220, 0, .1, 0)
    duration = audio_server.getBufferSize() / audio_server.getSamplingRate()
    oscillator.out(0, dur=duration)
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        assert len(stops) == 1
        assert oscillator._getStream().isPlaying()
    finally:
        audio_server.stop()


def test_duration_can_release_current_owner(audio_server):
    import pyo
    owners, destroyed = [], []

    class ReleasingSine(native.Sine_base):
        def stop(self, *args, **kwargs):
            owners.clear()

        def __del__(self):
            destroyed.append(True)

    owners.append(ReleasingSine(220, 0, .1, 0))
    owners[0].out(0, dur=audio_server.getBufferSize() / audio_server.getSamplingRate())
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        assert not owners
        assert destroyed == [True]
        assert audio_server.getNumberOfStreams() == 0
    finally:
        audio_server.stop()


@pytest.mark.parametrize("factor", [2, -2])
def test_resampling_streams(audio_server, factor):
    import pyo
    audio_server.beginResamplingBlock(factor)
    oscillator = pyo.Sine(317.25, mul=.1)
    audio_server.endResamplingBlock()
    output = pyo.Resample(oscillator).out()
    audio_server.start()
    try:
        for _ in range(20):
            audio_server.process()
        assert math.isfinite(output.get())
        assert output.get() != 0
    finally:
        audio_server.stop()


@pytest.mark.parametrize("kind", ["sine", "chorus"])
def test_owned_stream_survives_owner_safely(audio_server, kind):
    import pyo
    source = native.Sine_base()
    count = audio_server.getNumberOfStreams()
    oscillator = native.Sine_base() if kind == "sine" else native.Chorus_base(source)
    stream = oscillator._getStream()
    identity = stream.getId()
    oscillator.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(stream.getValue())
    del oscillator
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
    assert stream.getId() == identity
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError, match="live sample buffer"):
        stream.getValue()
    audio_server.process()
    audio_server.stop()


@pytest.mark.parametrize("kind,methods", [
    ("sine", ["setFreq", "setPhase", "setMul", "setAdd", "setSub", "setDiv"]),
    ("chorus", ["setDepth", "setFeedback", "setMix", "setMul", "setAdd", "setSub", "setDiv"]),
])
def test_owned_parameters_release_replaced_streams(audio_server, kind, methods):
    import pyo
    source = native.Sine_base()
    oscillator = native.Sine_base() if kind == "sine" else native.Chorus_base(source)
    count = audio_server.getNumberOfStreams()

    class InvalidStream:
        def _getStream(self):
            return object()

    class InvalidNumber:
        def __float__(self):
            raise ValueError("conversion failed")

        def __add__(self, other):
            return self

    for name in methods:
        setter = getattr(oscillator, name)
        for _ in range(3):
            control = native.Sine_base(0, 0, 1, .25)
            setter(control)
            del control
            assert audio_server.getNumberOfStreams() == count + 1
            with pytest.raises(TypeError, match="initialized audio stream"):
                setter(InvalidStream())
            with pytest.raises(ValueError, match="conversion failed"):
                setter(InvalidNumber())
            setter(.25)
            gc.collect()
            assert audio_server.getNumberOfStreams() == count
    oscillator.play()
    audio_server.start()
    audio_server.process()
    assert math.isfinite(oscillator._getStream().getValue())
    audio_server.stop()


def test_owned_parameter_cycle_unregisters_both_objects(audio_server):
    import pyo
    count = audio_server.getNumberOfStreams()
    sine = native.Sine_base()
    chorus = native.Chorus_base(sine)
    sine.setFreq(chorus)
    sine_stream, chorus_stream = sine._getStream(), chorus._getStream()
    del sine, chorus
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
    assert len(audio_server.getStreams()) == count
    for stream in (sine_stream, chorus_stream):
        with pytest.raises(RuntimeError, match="live sample buffer"):
            stream.getValue()


@pytest.mark.parametrize("kind,parameters", [
    ("sine", {"freq": ("setFreq", 1000), "phase": ("setPhase", 0)}),
    ("chorus", {"depth": ("setDepth", 1), "feedback": ("setFeedback", .5), "mix": ("setMix", .5)}),
])
def test_native_parameter_properties(audio_server, kind, parameters):
    import pyo
    source = native.Sine_base(0, .25)
    source.play()
    oscillator = native.Sine_base(0, .25) if kind == "sine" else native.Chorus_base(source)
    # Defaults are provided by native state, including unboxed scalar controls.
    defaults = native.Sine_base() if kind == "sine" else native.Chorus_base(source)
    for name, (_, default) in parameters.items():
        assert getattr(defaults, name) == default
    del defaults
    for name, (method, _) in dict(parameters, mul=("setMul", 1), add=("setAdd", 0)).items():
        setter = getattr(oscillator, method)
        setter(.375)
        assert getattr(oscillator, name) == .375
        control = native.Sine_base(0, .25, .5)
        setattr(oscillator, name, control)
        assert getattr(oscillator, name) is control
        del control
        count = audio_server.getNumberOfStreams()
        setattr(oscillator, name, .25)
        gc.collect()
        assert getattr(oscillator, name) == .25
        assert audio_server.getNumberOfStreams() == count - 1
        with pytest.raises(TypeError):
            delattr(oscillator, name)
        assert getattr(oscillator, name) == .25
    # Attribute writes and scalar sub/div must affect the actual native output.
    if kind == "sine":
        oscillator.freq = 0
        oscillator.phase = .25
    else:
        oscillator.mix = 0
    oscillator.mul = 2
    oscillator.setDiv(4)
    oscillator.setDiv(0)
    oscillator.setSub(.2)
    assert oscillator.mul == .25
    assert oscillator.add == -.2
    oscillator.play()
    audio_server.start()
    try:
        audio_server.process()
        assert math.isclose(oscillator._getStream().getValue(), .05, abs_tol=1e-6)
    finally:
        audio_server.stop()


@pytest.mark.parametrize("factor", [2, -2])
def test_native_object_configuration_survives_resampling_block(audio_server, factor):
    import pyo
    rate = audio_server.getSamplingRate()
    frames = audio_server.getBufferSize()
    scale = factor if factor > 0 else 1 / -factor
    audio_server.beginResamplingBlock(factor)
    assert audio_server.getSamplingRate() == rate * scale
    assert audio_server.getBufferSize() == int(frames * scale)
    oscillator = native.Sine_base(317.25)
    audio_server.endResamplingBlock()
    assert audio_server.getSamplingRate() == rate
    assert audio_server.getBufferSize() == frames
    oscillator.play()
    audio_server.start()
    try:
        audio_server.process()
        expected = math.sin(2 * math.pi * 317.25 * (int(frames * scale) - 1) / (rate * scale))
        assert math.isclose(oscillator._getStream().getValue(), expected, abs_tol=1e-4)
    finally:
        audio_server.stop()


def test_native_resampling_rejects_invalid_updates(audio_server):
    audio_server.beginResamplingBlock(2)
    rate, frames = audio_server.getSamplingRate(), audio_server.getBufferSize()
    for factor in (0, 3, -3, -(2 ** 31), 2 ** 30, -(2 ** 20)):
        with pytest.raises(ValueError):
            audio_server.beginResamplingBlock(factor)
        assert audio_server.getSamplingRate() == rate
        assert audio_server.getBufferSize() == frames
    audio_server.endResamplingBlock()
