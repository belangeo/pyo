"""Triggered random, sequencing, envelope and callback native boundaries."""
import gc

import pytest
import pyo


def construct(name, source, second):
    factory = getattr(pyo, name + '_base')
    if name in ['Timer', 'NextTrig']:
        return factory(source[0], second[0])
    if name in ['TrigChoice', 'Iter']:
        return factory(source[0], [.2, .7])
    if name in ['TrigLinseg', 'TrigExpseg']:
        return factory(source[0], [(0., .2), (.003, .8)])
    if name == 'TrigFunc':
        return factory(source[0], lambda: None)
    return factory(source[0])


NAMES = ['TrigRandInt', 'TrigRand', 'TrigChoice', 'TrigFunc', 'TrigLinseg', 'TrigExpseg',
         'TrigXnoise', 'TrigXnoiseMidi', 'Counter', 'Thresh', 'Percent', 'Timer', 'Iter',
         'Count', 'NextTrig', 'TrigVal']


@pytest.mark.parametrize('name', NAMES)
def test_checked_source_connections(audio_server, name):
    source, second = pyo.Sig(1), pyo.Sig(0)
    obj = construct(name, source, second)
    previous = obj.input
    for value in [None, object(), .3]:
        with pytest.raises((AttributeError, TypeError, ValueError)):
            obj.input = value
        assert obj.input is previous
    with pytest.raises(TypeError):
        del obj.input
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.2)
    audio_server.endResamplingBlock()
    with pytest.raises((TypeError, ValueError)):
        obj.input = short[0]
    assert obj.input is previous
    with pytest.raises((TypeError, AttributeError)):
        obj.server = None


@pytest.mark.parametrize('name,parameter', [('TrigRandInt', 'max'), ('TrigRand', 'min'),
    ('TrigRand', 'max'), ('TrigXnoise', 'x1'), ('TrigXnoise', 'x2'),
    ('TrigXnoiseMidi', 'x1'), ('TrigXnoiseMidi', 'x2'), ('Thresh', 'threshold'),
    ('Percent', 'percent'), ('TrigVal', 'value')])
def test_checked_scalar_audio_parameters(audio_server, name, parameter):
    source = pyo.Sig(1)
    obj = construct(name, source, source)
    provider = pyo.Sig(.4)
    setattr(obj, parameter, provider[0])
    assert getattr(obj, parameter) is provider[0]
    with pytest.raises((TypeError, ValueError, AttributeError)):
        setattr(obj, parameter, object())
    assert getattr(obj, parameter) is provider[0]
    with pytest.raises(TypeError):
        delattr(obj, parameter)
    setattr(obj, parameter, .25)
    assert getattr(obj, parameter) == .25


@pytest.mark.parametrize('name', ['TrigChoice', 'Iter', 'TrigLinseg', 'TrigExpseg'])
def test_list_failures_leave_previous_configuration_usable(audio_server, name):
    source = pyo.Sig(1)
    obj = construct(name, source, source)
    setter = obj.setList if name in ['TrigLinseg', 'TrigExpseg'] else obj.setChoice
    for invalid in [[], object(), [object()]]:
        with pytest.raises((TypeError, ValueError, AttributeError)):
            setter(invalid)
    obj.play()
    audio_server.start()
    audio_server.process()


@pytest.mark.parametrize('name', ['TrigLinseg', 'TrigExpseg'])
def test_pending_points_do_not_interrupt_active_segment(audio_server, name):
    source = pyo.Sig(0)
    obj = getattr(pyo, name)(source, [(0, .2), (.2, .8)]).play()
    audio_server.start()
    source.value = 1
    audio_server.process()
    source.value = 0
    audio_server.process()
    current = obj.get()
    replacement = [(0, -.4), (.01, -.2)]
    obj.setList(replacement)
    replacement[:] = []
    audio_server.process()
    assert obj.get() >= current
    source.value = 1
    audio_server.process()
    assert obj.get() == pytest.approx(-.4, abs=1e-3)


def test_iter_keeps_selected_old_audio_source_alive(audio_server):
    source = pyo.Sig(1)
    provider = pyo.Sig(.7)
    obj = pyo.Iter(source, [provider]).play()
    audio_server.start()
    audio_server.process()
    source.value = 0
    obj.setChoice([.2, .3])
    del provider
    gc.collect()
    audio_server.process()
    assert obj.get() == pytest.approx(.7)
    source.value = 1
    audio_server.process()
    assert obj.get() == pytest.approx(.2)


def test_callback_reentry_updates_later_triggers_in_same_block(audio_server):
    source = pyo.Sig(1)
    events = []
    obj = None

    def replacement(value):
        events.append(value)

    def first(value):
        events.append(value)
        obj.setFunction(replacement)
        obj.setArg('new')
        gc.collect()

    obj = pyo.TrigFunc(source, first, arg='old').play()
    audio_server.start()
    audio_server.process()
    assert events == ['old'] + ['new'] * (audio_server.getBufferSize() - 1)
    with pytest.raises(TypeError):
        obj[0].setFunction(object())


def test_callback_input_replacement_retains_current_block(audio_server):
    sources = [pyo.Sig(1)]
    replacement = pyo.Sig(0)
    events = []
    obj = None

    def callback():
        events.append(1)
        obj.input = replacement[0]
        sources.clear()
        gc.collect()

    obj = pyo.TrigFunc_base(sources[0][0], callback)
    obj.play()
    audio_server.start()
    audio_server.process()
    assert len(events) == audio_server.getBufferSize()
    audio_server.process()
    assert len(events) == audio_server.getBufferSize()


@pytest.mark.parametrize('name', NAMES)
def test_cycle_collection_unregisters_trigger_streams(audio_server, name):
    source = pyo.Sig(1)
    count = audio_server.getNumberOfStreams()
    obj = construct(name, source, source)
    stream = obj._getStream()
    obj.input = obj
    del obj, stream
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_callback_error_aborts_only_the_current_block(audio_server, capsys):
    source = pyo.Sig(1)
    events = []

    def callback():
        events.append(1)
        raise RuntimeError('trigger callback test')

    obj = pyo.TrigFunc(source, callback).play()
    audio_server.start()
    audio_server.process()
    assert events == [1]
    assert 'trigger callback test' in capsys.readouterr().err
    obj.setFunction(lambda: events.append(2))
    audio_server.process()
    assert events == [1] + [2] * audio_server.getBufferSize()


def test_midi_range_preserves_reversed_and_outside_endpoints(audio_server):
    source = pyo.Sig(1)
    obj = pyo.TrigXnoiseMidi(source, mrange=(150, -10)).play()
    obj[0].setRange(150, -10)
    with pytest.raises((ValueError, OverflowError)):
        obj[0].setRange(2**31 - 1, 2**31 - 1)
    with pytest.raises(TypeError):
        obj[0].setRange((10, 30))
    audio_server.start()
    audio_server.process()
    assert 0 <= obj.get() <= 127
