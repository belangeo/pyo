"""Remaining metro generator behavior, polyphonic views, pattern updates and ownership."""
import gc

import pytest
import pyo


def producer(family, poly=2):
    if family == 'Seqer':
        return pyo.Seqer_base(.0013, [1, 2], poly)
    if family == 'Clouder':
        return pyo.Clouder_base(3500, poly)
    if family == 'Beater':
        return pyo.Beater_base(.0013, 8, 90, 60, 35, poly)
    return pyo.TrigBurster_base(pyo.Sig(0)[0], .0011, 3, 1.2, .8, poly)


VIEWS = [('Seqer', 'Seq'), ('Clouder', 'Cloud')]
VIEWS += [('Beater', 'Beat' + suffix) for suffix in ('', 'TapStream', 'AmpStream', 'DurStream', 'EndStream')]
VIEWS += [('TrigBurster', 'TrigBurst' + suffix) for suffix in ('', 'TapStream', 'AmpStream', 'DurStream', 'EndStream')]


@pytest.mark.parametrize('family,view_type', VIEWS)
def test_typed_views_arithmetic_and_failed_construction(audio_server, family, view_type):
    owner = producer(family).play()
    constructor = getattr(pyo, view_type + '_base')
    raw, view = constructor(owner, 1).play(), constructor(owner, 1).play()
    initial = audio_server.getNumberOfStreams()
    for channel in (-1, 2):
        with pytest.raises(ValueError):
            constructor(owner, channel)
        assert audio_server.getNumberOfStreams() == initial
    with pytest.raises(TypeError):
        constructor(pyo.Sig(.25)[0])
    for identity in ('server', 'stream'):
        with pytest.raises((TypeError, AttributeError)):
            setattr(view, identity, None)
    mul, add = pyo.Sig(.5), pyo.Sig(.25)
    audio_server.start()
    try:
        for mul_mode in range(3):
            for add_mode in range(3):
                if mul_mode == 0:
                    view.mul = .75
                elif mul_mode == 1:
                    view.mul = mul[0]
                else:
                    view.setDiv(mul[0])
                if add_mode == 0:
                    view.add = .125
                elif add_mode == 1:
                    view.add = add[0]
                else:
                    view.setSub(add[0])
                audio_server.process()
                expected = raw._getStream().getValue()
                expected = expected * (.75 if mul_mode == 0 else .5) if mul_mode < 2 else expected / .5
                expected += .125 if add_mode == 0 else .25 if add_mode == 1 else -.25
                assert view._getStream().getValue() == pytest.approx(expected, rel=2e-6, abs=2e-7)
        for parameter in ('mul', 'add'):
            previous = getattr(view, parameter)
            with pytest.raises((TypeError, AttributeError)):
                setattr(view, parameter, object())
            assert getattr(view, parameter) is previous
    finally:
        audio_server.stop()


@pytest.mark.parametrize('family,view_type', VIEWS)
def test_component_retains_producer_and_detaches_after_release(audio_server, family, view_type):
    owner = producer(family).play()
    stream = owner._getStream()
    view = getattr(pyo, view_type + '_base')(owner).play()
    del owner
    gc.collect()
    assert stream.isPlaying()
    output = view._getStream()
    del view
    gc.collect()
    assert not stream.isPlaying() and not output.isPlaying()
    with pytest.raises(RuntimeError):
        output.getValue()


@pytest.mark.parametrize('family,parameter', [('Seqer', 'time'), ('Seqer', 'speed'),
                                              ('Clouder', 'density'), ('Beater', 'time'),
                                              ('TrigBurster', 'input')])
def test_control_cycles_detach_producer(audio_server, family, parameter):
    class Provider:
        def __init__(self):
            self.source = pyo.Sig(.0013)[0]

        def _getStream(self):
            return self.source._getStream()

    owner, control = producer(family).play(), Provider()
    setattr(owner, parameter, control)
    control.consumer = owner
    stream = owner._getStream()
    del owner, control
    gc.collect()
    assert not stream.isPlaying()


@pytest.mark.parametrize('family,parameter', [('Seqer', 'time'), ('Seqer', 'speed'),
                                              ('Clouder', 'density'), ('Beater', 'time'),
                                              ('TrigBurster', 'input')])
def test_checked_control_updates(audio_server, family, parameter):
    owner = producer(family)
    previous = getattr(owner, parameter)
    with pytest.raises((TypeError, ValueError, AttributeError)):
        setattr(owner, parameter, object())
    assert getattr(owner, parameter) == previous
    with pytest.raises(TypeError):
        delattr(owner, parameter)
    audio_server.beginResamplingBlock(-2)
    try:
        short = pyo.Sig(.0013)
    finally:
        audio_server.endResamplingBlock()
    with pytest.raises((TypeError, ValueError)):
        setattr(owner, parameter, short[0])
    assert getattr(owner, parameter) == previous


@pytest.mark.parametrize('family', ['Seqer', 'Clouder', 'Beater', 'TrigBurster'])
def test_invalid_polyphony_leaves_no_streams(audio_server, family):
    source = pyo.Sig(0)
    initial = audio_server.getNumberOfStreams()
    for poly in (0, -1, 2**31 - 1):
        with pytest.raises((ValueError, OverflowError)):
            if family == 'TrigBurster':
                pyo.TrigBurster_base(source[0], poly=poly)
            else:
                getattr(pyo, family + '_base')(poly=poly)
        gc.collect()
        assert audio_server.getNumberOfStreams() == initial


def test_sequence_preparation_and_invalid_updates(audio_server):
    durations = [2, .5, 1]
    obj, reference = pyo.Seq(.0013, [1, 2], poly=2).play(), pyo.Seq(.0013, [1, 2], poly=2).play()
    obj.setSeq(durations)
    reference.setSeq(list(durations))
    durations[:] = [9]
    for invalid in ([], [object()], [float('nan')], [-1]):
        with pytest.raises((TypeError, ValueError)):
            obj._base_players[0].setSeq(invalid)
    audio_server.start()
    try:
        for _ in range(20):
            audio_server.process()
            assert obj.get(all=True) == reference.get(all=True)
    finally:
        audio_server.stop()


def test_presets_and_pattern_settings_are_transactional(audio_server):
    owner = producer('Beater')
    owner.setPresets([[8, 1, 0, 1, 0, 0, 1, 0, 1]])
    expected = owner.getPresets()
    for bad in (None, [[]], [[0]], [[65] + [1] * 65], [[3, 1]], [[1, object()]],
                [[1, 2**80]], [[1, 1]] * 33):
        with pytest.raises((TypeError, ValueError, OverflowError)):
            owner.setPresets(bad)
        assert owner.getPresets() == expected
    for bad in (0, 65, 2**80):
        with pytest.raises((ValueError, OverflowError)):
            owner.setTaps(bad)
    for bad in (-1, 32):
        with pytest.raises(IndexError):
            owner.recall(bad)
        with pytest.raises(IndexError):
            owner.store(bad)
    with pytest.raises(ValueError):
        owner.recall(31)
    owner.setWeights(weight2=65)
    owner.recall(0)
    assert owner.getPresets() == expected


@pytest.mark.parametrize('factor', [-2, 2])
def test_effective_configuration_and_view_mismatch(audio_server, factor):
    audio_server.beginResamplingBlock(factor)
    try:
        source = pyo.Sig(0)
        objects = [pyo.Seqer_base(.0013, [1, 2], 2), pyo.Clouder_base(3500, 2),
                   pyo.Beater_base(.0013, 8, 90, 60, 35, 2),
                   pyo.TrigBurster_base(source[0], poly=2)]
        views = [pyo.Seq_base(objects[0]), pyo.Cloud_base(objects[1]),
                 pyo.Beat_base(objects[2]), pyo.TrigBurst_base(objects[3])]
        for owner in objects:
            owner.play()
    finally:
        audio_server.endResamplingBlock()
    with pytest.raises(ValueError):
        pyo.Seq_base(objects[0])
    audio_server.start()
    try:
        for _ in range(5):
            audio_server.process()
        assert all(view._getStream().isPlaying() for view in views)
    finally:
        audio_server.stop()


def test_failed_random_constructor_preserves_shared_rng():
    def render(fail):
        server = pyo.Server(sr=8000, buffersize=17, audio='manual').boot()
        server.setGlobalSeed(12345)
        noise = pyo.Noise()
        if fail:
            with pytest.raises((TypeError, AttributeError)):
                pyo.Beater_base(time=object())
            with pytest.raises((TypeError, AttributeError)):
                pyo.Clouder_base(density=object())
        server.start()
        try:
            server.process()
            return noise.get()
        finally:
            server.stop()
            server.shutdown()
    assert render(False) == render(True)


def test_trig_rearm_scheduling_and_self_cycle(audio_server):
    obj = pyo.Trig_base()
    stream = obj._getStream()
    block_time = audio_server.getBufferSize() / audio_server.getSamplingRate()
    obj.play(delay=2 * block_time, dur=2 * block_time)
    obj.mul = obj
    del obj
    gc.collect()
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('family,parameter', [('Seqer', 'time'), ('Seqer', 'speed'), ('Beater', 'time')])
def test_invalid_audio_control_recovers(audio_server, family, parameter):
    control = pyo.Sig(float('nan'))
    if family == 'Seqer':
        owner = pyo.Seqer_base(1e-9, [1], 1)
        view = pyo.Seq_base(owner)
    else:
        owner = pyo.Beater_base(1e-9, 8, 100, 100, 100, 1)
        view = pyo.Beat_base(owner)
    setattr(owner, parameter, control[0])
    owner.play()
    audio_server.start()
    try:
        audio_server.process()
        assert view._getStream().getValue() == 0
        control.value = 1 if parameter == 'speed' else 1e-9
        audio_server.process()
        assert view._getStream().getValue() == 1
    finally:
        audio_server.stop()


def test_one_shot_completion_uses_native_stop(audio_server):
    class Player(pyo.Seqer_base):
        def stop(self, *args, **kwargs):
            raise AssertionError('rendering called a Python stop override')
    owner = Player(1e-9, [1], 1, 1).play()
    audio_server.start()
    try:
        audio_server.process()
        assert owner._getStream().isPlaying()
        audio_server.process()
        assert not owner._getStream().isPlaying()
    finally:
        audio_server.stop()


def test_facade_sequence_validation_preserves_properties(audio_server):
    obj = pyo.Seq(.0013, [[1, 2], [2, 1]])
    previous = obj.seq
    for bad in ([], [[]], [[1], []], [[1], [-1]], [[1], [float('nan')]]):
        with pytest.raises((TypeError, ValueError)):
            obj.setSeq(bad)
        assert obj.seq is previous
    before = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        pyo.Seq(seq=[])
    with pytest.raises(ValueError):
        pyo.Beat(taps=[8, 65])
    assert audio_server.getNumberOfStreams() == before
