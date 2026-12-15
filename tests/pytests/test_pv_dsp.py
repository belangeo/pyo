"""Native PV frame ownership, behavior, callbacks, live preparation and legacy bridges."""
import gc
import math

import pytest
import pyo
from pyo.lib import _core as native


@pytest.mark.parametrize('size,overlaps', [(0, 4), (-1, 4), (4, 4), (32, 0),
                                         (32, -1), (32, 3), (32, 64), (2**31, 4)])
def test_invalid_analysis_dimensions(audio_server, size, overlaps):
    source = pyo.Sig(1)
    before = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError, OverflowError)):
        native.PVAnal_base(source[0], size, overlaps)
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


def test_effective_dimensions_and_failed_edits(audio_server):
    source = pyo.Sig(1)
    analysis = pyo.PVAnal(source, size=17, overlaps=4)
    assert analysis.size == 32
    descriptor = analysis[0]._getPVStream()
    analysis.setOverlaps(3)
    assert analysis.overlaps == 4
    for bad in [0, -1, 2**31]:
        with pytest.raises((ValueError, OverflowError)):
            analysis.setSize(bad)
        assert analysis.size == 32
        with pytest.raises((ValueError, OverflowError)):
            analysis.setOverlaps(bad)
        assert analysis.overlaps == 4
    analysis.setSize(64)
    assert analysis[0]._getPVStream() is descriptor
    assert analysis.size == 64
    with pytest.raises(TypeError):
        analysis[0].setCallback(3)
    with pytest.raises((ValueError, OverflowError)):
        analysis[0].setWinType(2**40)


def test_descriptor_owner_and_detachment(audio_server):
    source = pyo.Sig(1)
    before = audio_server.getNumberOfStreams()
    analysis = native.PVAnal_base(source[0], 32, 4).play()
    descriptor = analysis._getPVStream()
    schedule = analysis._getStream()
    del analysis
    gc.collect()
    assert audio_server.getNumberOfStreams() == before + 1
    assert schedule.isPlaying()
    del descriptor
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    assert not schedule.isPlaying()
    with pytest.raises(RuntimeError):
        schedule.getValue()


@pytest.mark.parametrize('constructor', [native.PVVerb_base, native.PVSynth_base])
def test_pv_input_replacement_and_rollback(audio_server, constructor):
    source = pyo.Sine(3000)
    a = pyo.PVAnal(source, size=32)
    b = pyo.PVAnal(source, size=64, overlaps=8)
    processor = constructor(a[0])
    for bad in [source[0], object(), native.PVStream()]:
        with pytest.raises((TypeError, AttributeError)):
            processor.setInput(bad)
        assert processor.input is a[0]
    processor.input = b[0]
    assert processor.input is b[0]
    del a, b
    gc.collect()
    processor.play()
    audio_server.start()
    try:
        audio_server.process()
    finally:
        audio_server.stop()


def test_resize_following_and_arithmetic(audio_server):
    source = pyo.Sine(3000)
    rows = []
    analysis = pyo.PVAnal(source, size=32, overlaps=4, callback=lambda m, f: rows.append(len(m)))
    effect = pyo.PVVerb(analysis)
    output = pyo.PVSynth(effect, mul=.5, add=.1)
    audio_server.start()
    try:
        audio_server.process()
        assert rows and set(rows) == {16}
        rows.clear()
        analysis.size = 64
        analysis.overlaps = 8
        for _ in range(3):
            audio_server.process()
        assert rows and set(rows) == {32}
        assert math.isfinite(output.get())
        output[0].mul = 0
        output[0].add = .25
        audio_server.process()
        assert output.get() == .25
        output[0].setSub(.125)
        audio_server.process()
        assert output.get() == -.125
        effect[0].revtime = pyo.Sig(.8)[0]
        effect[0].damp = .2
        audio_server.process()
        assert math.isfinite(output.get())
    finally:
        audio_server.stop()


def test_callback_deferred_edits_and_replacement(audio_server):
    source, replacement = pyo.Sig(.3), pyo.Sig(0)
    observations = []
    def callback(magnitudes, frequencies):
        if not observations:
            observations.append((len(magnitudes), len(frequencies)))
            analysis[0].setSize(64)
            analysis[0].input = replacement[0]
            assert analysis[0].size == 32
            analysis[0].setCallback(None)
    analysis = pyo.PVAnal(source, size=32, callback=callback)
    output = pyo.PVSynth(analysis)
    audio_server.start()
    try:
        audio_server.process()
        assert observations == [(16, 16)]
        assert analysis.size == 32
        audio_server.process()
        assert analysis.size == 64
        assert analysis[0].input is replacement[0]
        assert math.isfinite(output.get())
    finally:
        audio_server.stop()


def test_callback_exception_and_recursive_render(audio_server, capfd):
    source = pyo.Sig(.3)
    errors = []
    def callback(m, f):
        analysis[0].setCallback(None)
        with pytest.raises(RuntimeError) as error:
            audio_server.process()
        errors.append(str(error.value))
        raise ValueError('intentional PV callback error')
    analysis = pyo.PVAnal(source, size=32, callback=callback)
    audio_server.start()
    try:
        audio_server.process()
        audio_server.process()
        assert len(errors) == 1 and 'Recursive' in errors[0]
        assert 'intentional PV callback error' in capfd.readouterr().err
    finally:
        audio_server.stop()


def test_callback_can_drop_parent(audio_server):
    source = pyo.Sig(.3)
    holder = {}
    frames = []
    def callback(m, f):
        holder.pop('analysis', None)
        gc.collect()
        frames.append(len(m))
    holder['analysis'] = pyo.PVAnal(source, size=32, callback=callback)
    audio_server.start()
    try:
        audio_server.process()
        assert frames and set(frames) == {16}
        gc.collect()
        audio_server.process()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('effect_type', [pyo.PVTranspose, pyo.PVGate, pyo.PVDelay])
def test_native_effect_chain_retains_output_owner(audio_server, effect_type):
    source = pyo.Sine(3000)
    before = audio_server.getNumberOfStreams()
    analysis = pyo.PVAnal(source, size=1024, overlaps=4)
    if effect_type is pyo.PVDelay:
        delays, feedback = pyo.DataTable(512), pyo.DataTable(512)
        node = effect_type(analysis, delays, feedback, maxdelay=1)
    else:
        node = effect_type(analysis)
    effect = pyo.PVVerb(node)
    output = pyo.PVSynth(effect)
    descriptor = node[0]._getPVStream()
    audio_server.start()
    try:
        for _ in range(6):
            audio_server.process()
        assert math.isfinite(output.get())
        analysis.setSize(2048)
        for _ in range(6):
            audio_server.process()
        assert math.isfinite(output.get())
    finally:
        audio_server.stop()
    del output, effect, node, analysis
    gc.collect()
    # Native descriptors retain the producer and its upstream graph until the last view disconnects.
    assert audio_server.getNumberOfStreams() > before
    del descriptor
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


def test_native_pv_reference_cycle(audio_server):
    source = pyo.Sig(1)
    before = audio_server.getNumberOfStreams()
    analysis = native.PVAnal_base(source[0], 32, 4)
    effect = native.PVTranspose_base(analysis, 1)
    analysis.setCallback(lambda m, f, owner=effect: None)
    del effect, analysis
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


@pytest.mark.parametrize('factor', [2, -2])
def test_effective_pv_configuration(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    source = pyo.Sine(3000)
    analysis = pyo.PVAnal(source, size=32)
    effect = pyo.PVVerb(analysis, revtime=pyo.Sig(.8), damp=pyo.Sig(.5))
    output = pyo.PVSynth(effect)
    audio_server.endResamplingBlock()
    audio_server.start()
    try:
        for _ in range(4):
            audio_server.process()
        assert math.isfinite(output.get())
    finally:
        audio_server.stop()


def test_incompatible_audio_control_preserves_connection(audio_server):
    source = pyo.Sine(3000)
    control = pyo.Sig(.8)
    analysis = pyo.PVAnal(source, size=32)
    effect = pyo.PVVerb(analysis, revtime=control)
    output = pyo.PVSynth(effect, mul=.5, add=.1)
    audio_server.beginResamplingBlock(-2)
    short_control = pyo.Sig(.3)
    audio_server.endResamplingBlock()
    with pytest.raises(TypeError):
        effect[0].setRevtime(short_control[0])
    assert effect[0].revtime is control[0]
    with pytest.raises(TypeError):
        output[0].setMul(short_control[0])
    assert output[0].mul == .5
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(output.get())
    finally:
        audio_server.stop()


def test_analysis_rejects_short_audio_source(audio_server):
    source = pyo.Sine(3000)
    analysis = pyo.PVAnal(source, size=32)
    audio_server.beginResamplingBlock(-2)
    short_source = pyo.Sine(1000)
    audio_server.endResamplingBlock()
    with pytest.raises(TypeError):
        pyo.PVAnal(short_source, size=32)
    with pytest.raises(TypeError):
        analysis.setInput(short_source)
    assert analysis.input is source
    effect = pyo.PVVerb(analysis, revtime=.8)
    with pytest.raises(TypeError):
        effect.setRevtime(short_source)
    assert effect.revtime == .8
    audio_server.start()
    try:
        audio_server.process()
    finally:
        audio_server.stop()
