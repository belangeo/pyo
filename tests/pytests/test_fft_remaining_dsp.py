"""Remaining FFT migration behavior, source ownership and checked reconfiguration."""
import gc

import pytest
import pyo


@pytest.mark.parametrize('main_name,view_name', [
    ('FrameDeltaMain_base', 'FrameDelta_base'),
    ('FrameAccumMain_base', 'FrameAccum_base'),
    ('VectralMain_base', 'Vectral_base'),
])
def test_overlap_connections_and_ownership(audio_server, main_name, view_name):
    main_type, view_type = getattr(pyo, main_name), getattr(pyo, view_name)
    source, replacement = pyo.Sig(.2), pyo.Sig(.4)
    inputs = [source[0], source[0]]
    count = audio_server.getNumberOfStreams()
    for size, overlaps, values in [(0, 2, inputs), (3, 2, inputs), (32, 0, []), (32, 2, inputs[:1])]:
        with pytest.raises(ValueError):
            main_type(values, size, overlaps)
    with pytest.raises((TypeError, AttributeError)):
        main_type([source[0], object()], 32, 2)
    assert audio_server.getNumberOfStreams() == count
    main = main_type(inputs, 32, 2).play()
    view = view_type(main, 0).play()
    stream = main._getStream()
    with pytest.raises(ValueError):
        view_type(main, 2)
    with pytest.raises(TypeError):
        view_type(source[0], 0)
    # Mutating either the constructor list or a property result cannot bypass validation.
    inputs[0] = object()
    exposed = main.input
    exposed[0] = object()
    assert main.input[0] is source[0]
    with pytest.raises((TypeError, AttributeError, ValueError)):
        main.input = [replacement[0], object()]
    assert main.input == [source[0], source[0]]
    main.input = [replacement[0], replacement[0]]
    with pytest.raises(ValueError):
        main.setFrameSize(3)
    main.setFrameSize(64)
    view.setDiv(2)
    view.setSub(.1)
    del main, source, replacement
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert stream.isPlaying()
        assert view._getStream().isPlaying()
        view.stop()
        audio_server.process()
        assert view._getStream().getValue() == 0
        assert stream.isPlaying()
    finally:
        audio_server.stop()
    del view
    gc.collect()
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_vectral_native_controls(audio_server):
    source, control = pyo.Sig(.5), pyo.Sig(.7)
    main = pyo.VectralMain_base([source[0]], 32, 1)
    assert main.up == 1
    for name in ('up', 'down', 'damp'):
        setattr(main, name, control[0])
        assert getattr(main, name) is control[0]
        with pytest.raises((TypeError, AttributeError)):
            setattr(main, name, object())
        assert getattr(main, name) is control[0]
        setattr(main, name, .25)
        assert getattr(main, name) == .25
    main.input = [pyo.Vectral_base(main, 0)]
    del main
    gc.collect()


def test_matrix_synthesis_connections(audio_server):
    source = pyo.Sig(.2)
    matrix = pyo.NewMatrix(8, 8)
    obj = pyo.IFFTMatrix_base(matrix[0], source[0], source[0], 32)
    with pytest.raises((TypeError, AttributeError)):
        obj.index = object()
    assert obj.index is source[0]
    obj.phase = source[0]
    with pytest.raises(ValueError):
        obj.setSize(32, 32)
    with pytest.raises(ValueError):
        obj.setSize(3, 0)
    obj.setSize(64, 4)
    obj.setWinType(0)
    obj.mul = source[0]
    stream = obj._getStream()
    del matrix, source
    gc.collect()
    obj.play()
    audio_server.start()
    try:
        audio_server.process()
        assert stream.isPlaying()
    finally:
        audio_server.stop()
    del obj
    gc.collect()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_spectrum_checked_configuration(audio_server):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    for size in (0, 1, -1, 2**31-1):
        with pytest.raises(ValueError):
            pyo.Spectrum_base(source[0], size=size)
    assert audio_server.getNumberOfStreams() == count
    spectrum = pyo.Spectrum_base(source[0], size=33).play()
    for method in ('setSize', 'setWidth', 'setHeight'):
        with pytest.raises(ValueError):
            getattr(spectrum, method)(0)
    with pytest.raises((TypeError, AttributeError)):
        spectrum.input = object()
    spectrum.setSize(64)
    spectrum.setWinType(0)
    spectrum.setWidth(16)
    spectrum.setHeight(100)
    audio_server.start()
    try:
        audio_server.process()
        for frequency in (0, 1):
            for magnitude in (0, 1):
                spectrum.setFscaling(frequency)
                spectrum.setMscaling(magnitude)
                assert len(spectrum.display()) == 18
    finally:
        audio_server.stop()


def test_cvlverb_invalid_file_and_connections(audio_server, tmp_path):
    source = pyo.Sig(.1)
    count = audio_server.getNumberOfStreams()
    with pytest.raises(OSError):
        pyo.CvlVerb_base(source[0], str(tmp_path / 'missing.wav'))
    assert audio_server.getNumberOfStreams() == count
    path = str(tmp_path / 'impulse.wav')
    pyo.savefile([1., .5, .25, .1] * 8, path, sr=48000, channels=1)
    with pytest.raises(ValueError):
        pyo.CvlVerb_base(source[0], path, chnl=1)
    assert audio_server.getNumberOfStreams() == count
    obj = pyo.CvlVerb_base(source[0], path, size=512).play()
    obj.bal = source[0]
    assert obj.bal is source[0]
    with pytest.raises((TypeError, AttributeError)):
        obj.input = object()
    assert obj.input is source[0]
    obj.bal = .5
    assert obj.bal == .5
    obj.input = obj
    stream = obj._getStream()
    del obj
    gc.collect()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('processor', [pyo.FrameDelta, pyo.FrameAccum, pyo.Vectral])
def test_frame_facade_validation(audio_server, processor):
    source = pyo.Sig([.1, .2])
    for overlaps in (0, -1, 3):
        with pytest.raises(ValueError):
            processor(source, framesize=32, overlaps=overlaps)
    obj = processor(source, framesize=32, overlaps=2)
    with pytest.raises(ValueError):
        obj.setFrameSize([64, 3])
    assert obj.framesize == 32
    obj.setFrameSize(64)
    assert obj.framesize == 64


def test_matrix_facade_setters(audio_server):
    matrix = pyo.NewMatrix(8, 8)
    position, phase = pyo.Sig([.1, .2]), pyo.Sig([.3, .4])
    obj = pyo.IFFTMatrix(matrix, position, phase, size=32, overlaps=3)
    replacement = pyo.Sig([.5, .6])
    obj.setIndex(replacement)
    obj.setPhase(replacement)
    assert all(base.index is replacement[i % 2] for i, base in enumerate(obj._base_objs))
    assert all(base.phase is replacement[i % 2] for i, base in enumerate(obj._base_objs))
    with pytest.raises(ValueError):
        obj.setSize([64, 3])
    assert obj.size == 32
    obj.setSize(64)
    obj.setWinType(0)
    assert obj.size == 64 and obj.wintype == 0


@pytest.mark.parametrize('factor', [2, -2])
def test_remaining_fft_resampling_snapshot(audio_server, factor, tmp_path):
    path = str(tmp_path / 'impulse.wav')
    pyo.savefile([1., .5, .25, .1] * 8, path, sr=48000, channels=1)
    audio_server.beginResamplingBlock(factor)
    source = pyo.Sig(.2)
    matrix = pyo.NewMatrix(8, 8)
    mains, views = [], []
    for main_type, view_type in [(pyo.FrameDeltaMain_base, pyo.FrameDelta_base),
                                 (pyo.FrameAccumMain_base, pyo.FrameAccum_base),
                                 (pyo.VectralMain_base, pyo.Vectral_base)]:
        main = main_type([source[0]], 32, 1).play()
        mains.append(main)
        views.append(view_type(main, 0).play())
    inverse = pyo.IFFTMatrix_base(matrix[0], source[0], source[0], 32).play()
    spectrum = pyo.Spectrum_base(source[0], 32).play()
    reverb = pyo.CvlVerb_base(source[0], path, bal=0).play()
    audio_server.endResamplingBlock()
    audio_server.start()
    try:
        for _ in range(3):
            audio_server.process()
        assert reverb._getStream().getValue() == pytest.approx(.2)
        assert inverse._getStream().isPlaying()
        assert spectrum._getStream().isPlaying()
        assert all(view._getStream().isPlaying() for view in views)
        assert views[0]._getStream().getValue() == pytest.approx(0)
        for obj in [inverse, spectrum, reverb, *views, *mains]:
            obj.stop()
        audio_server.process()
        assert all(not obj._getStream().isPlaying() for obj in [inverse, spectrum, reverb, *views, *mains])
    finally:
        audio_server.stop()
