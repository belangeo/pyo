"""Matrix looping recorder and morph behavior, prepared connections and ownership."""
import gc

import pytest
import pyo


@pytest.mark.parametrize('kind', ['loop', 'morph'])
def test_checked_connections_and_failed_construction(audio_server, kind):
    source = pyo.Sig(.25)[0]
    target = pyo.NewMatrix(2, 1)[0]
    sources = [pyo.NewMatrix(2, 1)[0], pyo.NewMatrix(2, 1)[0]]
    constructor = pyo.MatrixRecLoop_base if kind == 'loop' else pyo.MatrixMorph_base
    args = (source, target) if kind == 'loop' else (source, target, sources)
    initial = audio_server.getNumberOfStreams()
    for bad in (None, object(), 0, []):
        with pytest.raises((TypeError, ValueError, AttributeError)):
            constructor(bad, *args[1:])
        assert audio_server.getNumberOfStreams() == initial
    obj = constructor(*args)
    for parameter in ('input', 'matrix'):
        previous = getattr(obj, parameter)
        for bad in (None, object(), 0):
            with pytest.raises((TypeError, ValueError, AttributeError)):
                setattr(obj, parameter, bad)
            assert getattr(obj, parameter) is previous
        with pytest.raises(TypeError):
            delattr(obj, parameter)
    for identity in ('server', 'stream'):
        with pytest.raises((TypeError, AttributeError)):
            setattr(obj, identity, None)
    replacement = pyo.Sig(.75)[0]
    obj.input = replacement
    assert obj.input is replacement
    if kind == 'morph':
        for bad in (None, (), [], [sources[0]], [object(), sources[0]],
                    [pyo.NewMatrix(1, 1)[0], sources[0]]):
            with pytest.raises((TypeError, ValueError, AttributeError)):
                obj.sources = bad
            assert obj.sources is sources
        with pytest.raises(ValueError):
            obj.matrix = pyo.NewMatrix(3, 2)[0]
        assert obj.matrix is target


def test_prepared_membership_keeps_owners_and_live_samples(audio_server):
    control = pyo.Sig(.25)
    first = pyo.NewMatrix(2, 1, [[0, 0]])[0]
    second = pyo.NewMatrix(2, 1, [[1, 1]])[0]
    target = pyo.NewMatrix(2, 1)[0]
    sources = [first, second]
    obj = pyo.MatrixMorph_base(control[0], target, sources).play()
    sources[:] = [object(), object()]
    del first, second
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert target.getData() == [[.25, .25]]
        with pytest.raises((TypeError, AttributeError)):
            obj.setSources(sources)
        audio_server.process()
        assert target.getData() == [[.25, .25]]
        sources[:] = [pyo.NewMatrix(2, 1, [[.5, .5]])[0], pyo.NewMatrix(2, 1, [[1, 1]])[0]]
        obj.setSources(sources)
        audio_server.process()
        assert target.getData() == [[.625, .625]]
        sources[0].setData([[.25, .25]])
        audio_server.process()
        assert target.getData() == [[.4375, .4375]]
        for matrix in sources + [target]:
            matrix.setData([[.75, .75, .75]])
        audio_server.process()
        assert target.getData() == [[.75, .75, .75]]
        sources[0].setData([[0, 0, 0]])
        audio_server.process()  # Growth exceeds prepared capacity until setMatrix.
        assert target.getData() == [[.75, .75, .75]]
        obj.setMatrix(target)
        audio_server.process()
        assert target.getData() == [[.1875, .1875, .1875]]
    finally:
        audio_server.stop()


@pytest.mark.parametrize('kind', ['loop', 'morph'])
def test_provider_cycles_detach_wrappers(audio_server, kind):
    class Provider:
        def __init__(self, source):
            self.source = source

        def _getStream(self):
            return self.source._getStream()

        def getMatrixStream(self):
            return self.source.getMatrixStream()

    input_owner = Provider(pyo.Sig(.2)[0])
    matrix_owner = Provider(pyo.NewMatrix(2, 1)[0])
    initial = audio_server.getNumberOfStreams()
    if kind == 'loop':
        obj = pyo.MatrixRecLoop_base(input_owner, matrix_owner).play()
        trigger = obj._getTriggerStream()
    else:
        obj = pyo.MatrixMorph_base(input_owner, matrix_owner, [matrix_owner, matrix_owner]).play()
    input_owner.consumer = obj
    matrix_owner.consumer = obj
    stream = obj._getStream()
    del obj, input_owner, matrix_owner
    if kind == 'loop':
        # The trigger owns its producer until the final consumer disconnects.
        gc.collect()
        assert stream.isPlaying()
        del trigger
    gc.collect()
    assert audio_server.getNumberOfStreams() < initial + 1
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_facade_dimension_failures_are_transactional(audio_server):
    source = pyo.Sig(.5)
    first, second = pyo.NewMatrix(2, 1), pyo.NewMatrix(2, 1)
    target = pyo.NewMatrix(2, 1)
    initial = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.MatrixMorph(source, target, [first])
    with pytest.raises(ValueError):
        pyo.MatrixMorph(source, pyo.NewMatrix(1, 1), [first, second])
    assert audio_server.getNumberOfStreams() == initial
    obj = pyo.MatrixMorph(source, target, [first, second])
    for method, value in [(obj.setSources, [first]),
                          (obj.setSources, [first, pyo.NewMatrix(1, 1)]),
                          (obj.setMatrix, pyo.NewMatrix(1, 1))]:
        with pytest.raises(ValueError):
            method(value)
        assert obj.matrix is target
        assert obj.sources == [first, second]
        assert obj[0].matrix is target[0]


@pytest.mark.parametrize('factor', [-2, 2])
def test_resampling_snapshot_and_silent_scheduling(audio_server, factor):
    target = pyo.NewMatrix(1, 1)
    sources = [pyo.NewMatrix(1, 1, [[.25]]), pyo.NewMatrix(1, 1, [[.75]])]
    audio_server.beginResamplingBlock(factor)
    try:
        source = pyo.Sig(.5)
        loop = pyo.MatrixRecLoop_base(source[0], target[0])
        morph = pyo.MatrixMorph_base(source[0], target[0], [item[0] for item in sources])
    finally:
        audio_server.endResamplingBlock()
    duration = audio_server.getBufferSize() / audio_server.getSamplingRate()
    loop.play(dur=duration * 2, delay=duration)
    morph.play(dur=duration * 2, delay=duration)
    audio_server.start()
    try:
        audio_server.process()
        assert target[0].getData() == [[0.0]]
        for _ in range(4):
            audio_server.process()
        assert target[0].getData() == [[.5]]
        assert not loop._getStream().isPlaying()
        assert not morph._getStream().isPlaying()
        assert loop._getStream().getValue() == morph._getStream().getValue() == 0
    finally:
        audio_server.stop()


@pytest.mark.parametrize('kind', ['loop', 'morph'])
def test_detached_and_short_input_rejected(audio_server, kind):
    source, target = pyo.Sig(.25)[0], pyo.NewMatrix(1, 1)[0]
    obj = (pyo.MatrixRecLoop_base(source, target) if kind == 'loop' else
           pyo.MatrixMorph_base(source, target, [target, target]))
    audio_server.beginResamplingBlock(-2)
    try:
        short = pyo.Sig(.3)
    finally:
        audio_server.endResamplingBlock()
    with pytest.raises((TypeError, ValueError)):
        obj.input = short[0]
    provider = pyo.Sine_base()
    stream = provider._getStream()
    del provider
    gc.collect()

    class Detached:
        def _getStream(self):
            return stream

    with pytest.raises((TypeError, RuntimeError)):
        obj.input = Detached()
    assert obj.input is source
