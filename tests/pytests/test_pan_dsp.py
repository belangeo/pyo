"""Panning extraction: behavior, prepared connections, scheduling and ownership."""
import gc
import math
import weakref

import pytest
import pyo

PAIRS = [(pyo.Panner_base,pyo.Pan_base), (pyo.SPanner_base,pyo.SPan_base),
         (pyo.Switcher_base,pyo.Switch_base)]


def process(server, blocks=1):
    server.start()
    try:
        for _ in range(blocks):
            server.process()
    finally:
        server.stop()


@pytest.mark.parametrize('producer_type,view_type', PAIRS)
@pytest.mark.parametrize('channels', [1,2,5])
def test_producer_connections_and_independent_views(audio_server,producer_type,view_type,channels):
    source = pyo.Sig(.25)
    replacement = pyo.Sig(.75)
    producer = producer_type(source[0],channels).play()
    view = view_type(producer,0).play()
    assert producer.input is source[0]
    process(audio_server)
    previous = view._getStream().getValue()
    producer.stop()
    source.value = .5
    process(audio_server)
    assert view._getStream().getValue() == previous
    producer.input = replacement[0]
    producer.play()
    process(audio_server)
    assert view._getStream().getValue() == pytest.approx(previous*3)
    for value in [-1,channels]:
        with pytest.raises(ValueError):view_type(producer,value)
    with pytest.raises(TypeError):view_type(source[0],0)
    for obj in [producer,view]:
        for field in ['server','stream']:
            with pytest.raises((TypeError,AttributeError)):setattr(obj,field,None)
    with pytest.raises((TypeError,AttributeError)):producer.input = object()
    assert producer.input is replacement[0]


@pytest.mark.parametrize('producer_type,view_type', PAIRS)
@pytest.mark.parametrize('factor', [-2,2])
def test_configuration_snapshots_and_view_retention(audio_server,producer_type,view_type,factor):
    audio_server.beginResamplingBlock(factor)
    try:
        source = pyo.Sine(219,mul=.2)
        producer = producer_type(source[0],4).play()
    finally:
        audio_server.endResamplingBlock()
    view = view_type(producer,0).play()
    stream = producer._getStream()
    del producer,source
    gc.collect()
    process(audio_server,4)
    assert math.isfinite(view._getStream().getValue())
    assert stream.isPlaying()
    del view
    gc.collect()
    with pytest.raises(RuntimeError):stream.getValue()


@pytest.mark.parametrize('producer_type,view_type', PAIRS)
def test_cycles_detach_producer_and_views(audio_server,producer_type,view_type):
    source = pyo.Sig(.2)
    initial = audio_server.getNumberOfStreams()
    producer = producer_type(source[0],4)
    view = view_type(producer,0)
    streams = [producer._getStream(),view._getStream()]
    producer.input = view
    del producer,view
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    for stream in streams:
        with pytest.raises(RuntimeError):stream.getValue()


def test_prepared_lists_and_live_stream_values(audio_server):
    class Provider:
        def __init__(self,value):
            self.source = pyo.Sig(value)[0]
            self.calls = 0
        def _getStream(self):
            self.calls += 1
            return self.source._getStream()
    first,second = Provider(.25),Provider(.75)
    inputs = [first,second]
    selector = pyo.Selector_base(inputs,voice=0).play()
    first_ref = weakref.ref(first)
    inputs[:] = [second,second]
    process(audio_server,3)
    assert selector._getStream().getValue() == .25
    assert (first.calls,second.calls) == (1,1)
    del first
    gc.collect()
    assert first_ref() is not None
    selector.setInputs(inputs)
    gc.collect()
    assert first_ref() is None
    process(audio_server)
    assert selector._getStream().getValue() == .75
    previous_calls = second.calls
    process(audio_server,3)
    assert second.calls == previous_calls
    second.source.value = .5
    process(audio_server)
    assert selector._getStream().getValue() == .5
    with pytest.raises(ValueError):selector.setInputs([second])
    with pytest.raises((TypeError,AttributeError)):selector.setInputs([second,object()])
    process(audio_server)
    assert selector._getStream().getValue() == .5


def test_voice_manager_prepared_triggers_and_release_before_allocation(audio_server):
    allocation = pyo.Sig(1)
    release = pyo.Sig(0)
    triggers = [release[0],release[0]]
    manager = pyo.VoiceManager_base(allocation[0],triggers).play()
    process(audio_server)
    assert manager._getStream().getValue() == -1
    release.value = 1
    process(audio_server)
    assert manager._getStream().getValue() == 0
    manager.setTriggers([])
    process(audio_server)
    assert manager._getStream().getValue() == -1
    with pytest.raises((TypeError,AttributeError)):manager.setTriggers([object()])
    with pytest.raises((TypeError,AttributeError)):manager.setTriggers(None)


@pytest.mark.parametrize('kind', ['selector','manager','mixer'])
def test_collection_of_list_route_cycles(audio_server,kind):
    source = pyo.Sig(.25)
    initial = audio_server.getNumberOfStreams()
    if kind == 'selector':
        obj = pyo.Selector_base([source[0],source[0]])
        obj.setInputs([obj,obj])
    elif kind == 'manager':
        obj = pyo.VoiceManager_base(source[0])
        obj.setTriggers([obj])
    else:
        obj = pyo.Mixer_base(2,.001)
        view = pyo.MixerVoice_base(obj,0)
        obj.addInput('self',view)
        view_stream = view._getStream()
        del view
    stream = obj._getStream()
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    with pytest.raises(RuntimeError):stream.getValue()
    if kind == 'mixer':
        with pytest.raises(RuntimeError):view_stream.getValue()


def test_mixer_route_edits_snapshots_default_views_and_zero_time(audio_server):
    first,second = pyo.Sig(.25),pyo.Sig(.75)
    mixer = pyo.Mixer_base(2,0).play()
    view = pyo.MixerVoice_base(mixer,0).play()
    mixer.addInput(('key',1),first[0])
    mixer.setAmp(('key',1),0,2)
    process(audio_server)
    assert view._getStream().getValue() == .5
    gains = mixer.gains
    gains[('key',1)][0] = 123
    inputs = mixer.inputs
    inputs[('key',1)] = second[0]
    process(audio_server)
    assert view._getStream().getValue() == .5
    mixer.addInput(('key',1),second[0])
    process(audio_server)
    assert view._getStream().getValue() == 0
    mixer.setAmp(('key',1),0,1)
    process(audio_server)
    assert view._getStream().getValue() == .75
    for channel in [-1,2]:
        with pytest.raises(ValueError):mixer.setAmp(('key',1),channel,1)
    with pytest.raises(KeyError):mixer.setAmp('absent',0,1)
    with pytest.raises(KeyError):mixer.delInput('absent')
    for time in [-1,float('nan'),float('inf'),1e100]:
        with pytest.raises(ValueError):mixer.setTime(time)
    for gain in [float('nan'),float('inf'),1e100]:
        with pytest.raises(ValueError):mixer.setAmp(('key',1),0,gain)
    mixer.delInput(('key',1))
    process(audio_server)
    assert view._getStream().getValue() == 0


def test_mixer_reentrant_provider_rejects_nested_edits(audio_server):
    source = pyo.Sig(.5)
    mixer = pyo.Mixer_base()
    class Provider:
        def _getStream(self):
            mixer.addInput('nested',source[0])
            return source[0]._getStream()
    with pytest.raises(RuntimeError):mixer.addInput('outer',Provider())
    assert mixer.inputs == {}
    mixer.addInput('ok',source[0])
    assert list(mixer.inputs) == ['ok']


@pytest.mark.parametrize('create', [
    lambda source:pyo.Panner_base(source,2,object()),
    lambda source:pyo.SPanner_base(source,2,object()),
    lambda source:pyo.Switcher_base(source,0),
    lambda source:pyo.Selector_base([]),
    lambda source:pyo.Selector_base([source]),
    lambda source:pyo.Selector_base([source,object()]),
    lambda source:pyo.VoiceManager_base(source,[object()]),
    lambda source:pyo.Mixer_base(0),
    lambda source:pyo.Mixer_base(2,-1),
])
def test_invalid_constructors_leave_registry_unchanged(audio_server,create):
    source = pyo.Sig(.2)
    count = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError,ValueError,AttributeError)):create(source[0])
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_facade_expansion_routing_and_fades(audio_server):
    source = pyo.Sig([.25,.5])
    pans = [pyo.Pan(source,outs=4,pan=[.2,.6]),pyo.SPan(source,outs=4,pan=[.2,.6]),
            pyo.Switch(source,outs=4,voice=[.2,2.6])]
    assert [len(obj) for obj in pans] == [8,8,8]
    mixer = pyo.Mixer(outs=3,chnls=2,time=0)
    mixer.addInput('a',source)
    mixer.setAmp('a',0,1)
    process(audio_server)
    assert [obj._getStream().getValue() for obj in mixer[0]] == [.25,.5]
    replacement = pyo.Sig([.5,.75])
    for obj in pans:obj.setInput(replacement,fadetime=0)
    process(audio_server,2)
    assert all(math.isfinite(value) for obj in pans for value in obj.get(all=True))
    mixer.clear()
    process(audio_server)
    assert [obj._getStream().getValue() for obj in mixer[0]] == [0,0]


def test_mixer_snapshots_hold_routes_stable_during_key_hashing(audio_server):
    source = pyo.Sig(.5)
    mixer = pyo.Mixer_base()
    class Key:
        editing = False
        def __hash__(self):
            if self.editing:
                mixer.delInput('other')
            return 42
    key = Key()
    mixer.addInput(key,source[0])
    mixer.addInput('other',source[0])
    key.editing = True
    for attribute in ['inputs','gains']:
        with pytest.raises(RuntimeError):getattr(mixer,attribute)
    key.editing = False
    assert set(mixer.inputs) == {key,'other'}
