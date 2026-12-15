"""Select/Change behavior, integer targets, checked connections and detector lifetimes."""
import gc

import pytest
import pyo


def construct(name, source):
    return pyo.Select_base(source) if name=='Select' else pyo.Change_base(source,1,0)


@pytest.mark.parametrize('name',['Select','Change'])
@pytest.mark.parametrize('parameter',['input','mul','add'])
def test_checked_properties_and_rejected_connections(audio_server, name, parameter):
    source=pyo.Sig(.2)
    obj=construct(name,source[0])
    setattr(obj,parameter,source[0])
    assert getattr(obj,parameter) is source[0]
    with pytest.raises((ValueError,TypeError,AttributeError)):
        setattr(obj,parameter,object())
    assert getattr(obj,parameter) is source[0]
    with pytest.raises(TypeError):
        delattr(obj,parameter)
    audio_server.beginResamplingBlock(-2)
    short=pyo.Sig(.3)
    audio_server.endResamplingBlock()
    with pytest.raises((ValueError,TypeError)):
        setattr(obj,parameter,short[0])
    assert getattr(obj,parameter) is source[0]
    for field in ['server','stream']:
        with pytest.raises((TypeError,AttributeError)):
            setattr(obj,field,None)
        with pytest.raises((TypeError,AttributeError)):
            delattr(obj,field)


@pytest.mark.parametrize('name',['Select','Change'])
@pytest.mark.parametrize('parameter',['input','mul','add'])
def test_cycles_detach_surviving_stream(audio_server, name, parameter):
    source=pyo.Sig(1)
    initial=audio_server.getNumberOfStreams()
    obj=construct(name,source[0]).play()
    stream=obj._getStream()
    setattr(obj,parameter,obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('name',['Select','Change'])
def test_retained_sources_and_detached_wrappers(audio_server, name):
    source=pyo.Sig(1)
    obj=construct(name,source[0]).play()
    del source
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue()==0
    finally:
        audio_server.stop()
    source=pyo.Sig(1)
    stream=source[0]._getStream()
    del source
    gc.collect()
    class Detached:
        def _getStream(self):
            return stream
    with pytest.raises((TypeError,RuntimeError)):
        obj.setInput(Detached())


@pytest.mark.parametrize('value',[-(1<<63),-1,0,1,(1<<24)+1,(1<<53)+1,(1<<63)-1])
def test_signed_64_bit_target_property(audio_server, value):
    source=pyo.Sig(0)
    obj=pyo.Select_base(source[0],value)
    assert obj.value==value
    obj.value=1
    obj.setValue(value)
    assert obj.value==value
    with pytest.raises(TypeError):
        del obj.value


@pytest.mark.parametrize('value',[None,1.5,[],object(),1<<63,-(1<<63)-1])
def test_failed_target_edits_preserve_value(audio_server, value):
    source=pyo.Sig(1)
    obj=pyo.Select_base(source[0],1)
    for update in [lambda:obj.setValue(value),lambda:setattr(obj,'value',value)]:
        with pytest.raises((ValueError,TypeError,OverflowError)):
            update()
        assert obj.value==1


@pytest.mark.parametrize('value',[[],[1,1.5],[1,1<<63],[-(1<<63)-1,2],None])
def test_facade_rejects_entire_target_list_before_mutation(audio_server, value):
    source=pyo.Sig(0)
    obj=pyo.Select(source,value=[1,2])
    with pytest.raises((ValueError,TypeError,OverflowError,pyo.PyoArgumentTypeError)):
        obj.setValue(value)
    assert obj.value==[1,2]
    assert [base.value for base in obj.getBaseObjects()]==[1,2]
    initial=audio_server.getNumberOfStreams()
    with pytest.raises((ValueError,TypeError,OverflowError,pyo.PyoArgumentTypeError)):
        pyo.Select(source,value=value)
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial


@pytest.mark.parametrize('name',['Select','Change'])
def test_constructor_failure_unwinds_registry(audio_server, name):
    source=pyo.Sig(1)
    initial=audio_server.getNumberOfStreams()
    with pytest.raises((ValueError,TypeError,AttributeError)):
        if name=='Select':
            pyo.Select_base(source[0],1,mul=object())
        else:
            pyo.Change_base(source[0],object(),0)
    with pytest.raises((ValueError,TypeError,AttributeError)):
        construct(name,object())
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial


@pytest.mark.parametrize('name',['Select','Change'])
def test_stop_play_preserves_history_and_input_replacement(audio_server, name):
    first,second=pyo.Sig(1),pyo.Sig(1)
    obj=construct(name,first[0]).play()
    if name=='Select':
        obj.value=1
    captures=pyo.DataTable(512)
    capture=pyo.TableRec(pyo.Dummy([obj]),captures,fadetime=0).play()
    audio_server.start()
    try:
        audio_server.process()
        assert captures.getTable()[0]==1
        obj.stop()
        obj.play()
        obj.input=second[0]
        capture.play()
        audio_server.process()
        assert captures.getTable()[0]==0
        second.value=0
        audio_server.process()
        second.value=1
        capture.play()
        audio_server.process()
        assert captures.getTable()[0]==1
    finally:
        audio_server.stop()


def test_select_target_edit_does_not_reset_previous_sample(audio_server):
    source=pyo.Sig(1)
    obj=pyo.Select_base(source[0],0).play()
    table=pyo.DataTable(512)
    capture=pyo.TableRec(pyo.Dummy([obj]),table,fadetime=0).play()
    audio_server.start()
    try:
        audio_server.process()
        obj.setValue(1)
        capture.play()
        audio_server.process()
        assert table.getTable()[0]==0
    finally:
        audio_server.stop()


def test_change_accumulates_subthreshold_steps(audio_server):
    source=pyo.Sig(0)
    obj=pyo.Change_base(source[0],1,0).play()
    table=pyo.DataTable(512)
    capture=pyo.TableRec(pyo.Dummy([obj]),table,fadetime=0).play()
    audio_server.start()
    try:
        for value,expected in [(0,0),(.000006,0),(.000012,1),(.000018,0),(.000024,1)]:
            source.value=value
            capture.play()
            audio_server.process()
            assert table.getTable()[0]==expected
    finally:
        audio_server.stop()
