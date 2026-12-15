"""Native recording histories, file packing, playback timing and Python ownership."""
import gc

import pytest
import pyo


def control():
    return pyo.ControlRead_base([.1,.8,.3])


def notes():
    return pyo.NoteinRead_base([60,64],[0,.01])


@pytest.mark.parametrize('constructor',[control,notes])
@pytest.mark.parametrize('parameter',['mul','add'])
def test_reader_checked_properties_and_cycles(audio_server, constructor, parameter):
    initial = audio_server.getNumberOfStreams()
    obj = constructor().play()
    stream = obj._getStream()
    setattr(obj,parameter,obj)
    assert getattr(obj,parameter) is obj
    with pytest.raises((TypeError,AttributeError)):
        setattr(obj,parameter,object())
    assert getattr(obj,parameter) is obj
    with pytest.raises(TypeError):
        delattr(obj,parameter)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('constructor',[control,notes])
def test_trigger_retains_producer_and_collects_cycle(audio_server, constructor):
    initial = audio_server.getNumberOfStreams()
    obj = constructor().play()
    trigger = obj._getTriggerStream()
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial+1
    del trigger
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial


@pytest.mark.parametrize('constructor',[control,notes])
@pytest.mark.parametrize('values',[[],(),[object()]])
def test_failed_value_edits_preserve_playback(audio_server, constructor, values):
    obj = constructor().play()
    with pytest.raises((TypeError,ValueError)):
        obj.setValues(values)
    obj.play()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue() == pytest.approx(0)
    finally:
        audio_server.stop()


@pytest.mark.parametrize('rate',[0,-1,48001,2**70,None,1.2])
def test_control_rate_validation(audio_server, rate):
    initial = audio_server.getNumberOfStreams()
    source = pyo.Sig(.2)
    for factory in [lambda:pyo.ControlRec_base(source[0],rate),lambda:pyo.ControlRead_base([1,2],rate)]:
        with pytest.raises((ValueError,TypeError,OverflowError)):
            factory()
    assert audio_server.getNumberOfStreams() == initial+1
    obj = control()
    with pytest.raises((ValueError,TypeError,OverflowError)):
        obj.setRate(rate)
    obj.setRate(1000)


@pytest.mark.parametrize('times',[[],(),[None],[float('nan')],[float('inf')],[1e300]])
def test_timestamp_rejection_is_transactional(audio_server, times):
    obj = notes().play()
    with pytest.raises((ValueError,TypeError,OverflowError)):
        obj.setTimestamps(times)
    obj.setTimestamps([-.1,0])


@pytest.mark.parametrize('constructor',[control,notes])
@pytest.mark.parametrize('loop',[-1,2,None,2**70])
def test_loop_validation(audio_server, constructor, loop):
    obj = constructor()
    with pytest.raises((ValueError,TypeError,OverflowError)):
        obj.setLoop(loop)
    obj.setLoop(1)


@pytest.mark.parametrize('mode',[-1,5,2**70,None])
def test_interpolation_validation(audio_server, mode):
    obj = control()
    with pytest.raises((ValueError,TypeError,OverflowError)):
        obj.setInterp(mode)
    obj.setInterp(3)


@pytest.mark.parametrize('finite',[False,True])
def test_control_history_snapshots_and_restart(audio_server, finite):
    source = pyo.Sig(.25)
    obj = pyo.ControlRec_base(source[0],1000,.01 if finite else 0).play()
    audio_server.start()
    try:
        for block in range(8):
            audio_server.process()
        first = obj.getData()
        assert first == obj.getData()
        first[0] = (999,999)
        assert obj.getData()[0] != first[0]
        obj.play()
        audio_server.process()
        second = obj.getData()
        if finite:
            assert len(second) == 11
        else:
            assert len(second) > len(first)
    finally:
        audio_server.stop()


def test_note_history_snapshots_keep_changes_across_restart(audio_server):
    pitch, velocity = pyo.Sig(60), pyo.Sig(.5)
    obj = pyo.NoteinRec_base(pitch[0],velocity[0]).play()
    audio_server.start()
    try:
        audio_server.process()
        first = obj.getData()
        assert first == [(0,60,.5)]
        assert obj.getData() == first
        obj.play()
        audio_server.process()
        assert obj.getData() == first
        pitch.value = 64
        audio_server.process()
        assert len(obj.getData()) == 2
        assert first == [(0,60,.5)]
    finally:
        audio_server.stop()


@pytest.mark.parametrize('kind,parameter',[('control','input'),('note','inputp'),('note','inputv')])
def test_recording_source_properties_and_cycles(audio_server, kind, parameter):
    source = pyo.Sig(.3)
    initial = audio_server.getNumberOfStreams()
    obj = pyo.ControlRec_base(source[0]) if kind=='control' else pyo.NoteinRec_base(source[0],source[0])
    stream = obj._getStream()
    setattr(obj,parameter,obj)
    with pytest.raises((ValueError,TypeError,AttributeError)):
        setattr(obj,parameter,object())
    assert getattr(obj,parameter) is obj
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_reentrant_playback_list_conversion(audio_server):
    values = []
    class Number:
        def __float__(self):
            values.clear()
            return .75
    values[:] = [Number()]
    obj = control()
    obj.setValues(values)
    obj.play()
    assert values == []


@pytest.mark.parametrize('channels,buffering',[(0,2),(-1,2),(2,0),(2,-1),(2**31-1,2**31-1)])
def test_record_invalid_dimensions_do_not_create_file(audio_server, tmp_path, channels, buffering):
    source = pyo.Sig(.2)
    path = tmp_path/'invalid.wav'
    initial = audio_server.getNumberOfStreams()
    with pytest.raises((ValueError,OverflowError,MemoryError)):
        pyo.Record_base([source[0]],str(path),channels,buffering=buffering)
    assert not path.exists()
    assert audio_server.getNumberOfStreams() == initial


def test_record_snapshot_connections_and_closed_file(audio_server, tmp_path):
    source = pyo.Sig(.25)
    inputs = [source[0]]
    obj = pyo.Record_base(inputs,str(tmp_path/'record.wav'),1,0,3,1).play()
    inputs[:] = [object()]
    audio_server.start()
    try:
        audio_server.process()
        with pytest.raises((ValueError,TypeError,AttributeError)):
            obj.setInput(inputs)
        obj.input = [source[0],source[0]]
        audio_server.process()
        obj.stop()
        obj.stop()
        with pytest.raises(OSError):
            obj.play()
    finally:
        audio_server.stop()
    info = pyo.sndinfo(str(tmp_path/'record.wav'))
    assert info[0] == audio_server.getBufferSize()*2


def test_record_failed_open_and_cycle_cleanup(audio_server, tmp_path):
    source = pyo.Sig(.2)
    initial = audio_server.getNumberOfStreams()
    with pytest.raises(OSError):
        pyo.Record_base([source[0]],str(tmp_path/'missing'/'file.wav'))
    assert audio_server.getNumberOfStreams() == initial
    obj = pyo.Record_base([source[0]],str(tmp_path/'cycle.wav'))
    stream = obj._getStream()
    obj.input = [obj]
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == initial
    with pytest.raises(RuntimeError):
        stream.getValue()
