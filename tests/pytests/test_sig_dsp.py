"""Signal initialization, ramp/callback behavior, checked controls and ownership."""
import gc
import math

import pytest
import pyo


FACTORIES=[pyo.Sig_base,pyo.SigTo_base,pyo.VarPort_base]
PARAMETERS=[('Sig','value'),('Sig','mul'),('Sig','add'),('SigTo','value'),('SigTo','time'),
            ('SigTo','mul'),('SigTo','add'),('VarPort','mul'),('VarPort','add')]


@pytest.mark.parametrize('name,parameter',PARAMETERS)
def test_checked_native_properties(audio_server, name, parameter):
    obj=getattr(pyo,name+'_base')(.3)
    provider=pyo.Sig(.2)
    setattr(obj,parameter,provider[0])
    assert getattr(obj,parameter) is provider[0]
    with pytest.raises((TypeError,ValueError,AttributeError)):
        setattr(obj,parameter,object())
    assert getattr(obj,parameter) is provider[0]
    with pytest.raises(TypeError):
        delattr(obj,parameter)
    audio_server.beginResamplingBlock(-2)
    short=pyo.Sig(.4)
    audio_server.endResamplingBlock()
    with pytest.raises((TypeError,ValueError)):
        setattr(obj,parameter,short[0])
    assert getattr(obj,parameter) is provider[0]
    for field in ['server','stream']:
        with pytest.raises((TypeError,AttributeError)):
            setattr(obj,field,None)


@pytest.mark.parametrize('name,parameter',PARAMETERS)
def test_cycles_detach_streams(audio_server, name, parameter):
    initial=audio_server.getNumberOfStreams()
    obj=getattr(pyo,name+'_base')(.3)
    stream=obj._getStream()
    setattr(obj,parameter,obj)
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('factory',FACTORIES)
def test_constructor_unwind(audio_server, factory):
    initial=audio_server.getNumberOfStreams()
    with pytest.raises((TypeError,ValueError,AttributeError)):
        factory(object())
    with pytest.raises((TypeError,ValueError,AttributeError)):
        factory(1,mul=object())
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial


def test_constructor_output_and_no_eager_setter_render(audio_server):
    signal=pyo.Sig_base(.4,mul=2,add=.1)
    ramp=pyo.SigTo_base(1,.001,.4,mul=2,add=.1)
    port=pyo.VarPort_base(1,.001,.4,mul=2,add=.1)
    assert signal._getStream().getValue()==pytest.approx(.9)
    assert ramp._getStream().getValue()==pytest.approx(.4)
    assert port._getStream().getValue()==pytest.approx(.4)
    signal.value=.8
    assert signal._getStream().getValue()==pytest.approx(.9)
    signal.play()
    audio_server.start()
    try:
        audio_server.process()
        assert signal._getStream().getValue()==pytest.approx(1.7)
    finally:
        audio_server.stop()


@pytest.mark.parametrize('factory',[pyo.SigTo_base,pyo.VarPort_base])
@pytest.mark.parametrize('time',[float('nan'),float('inf'),-float('inf'),1e300,-1e300])
def test_invalid_scalar_duration_is_transactional(audio_server, factory, time):
    obj=factory(1,.002)
    before=obj.time
    with pytest.raises((ValueError,OverflowError)):
        obj.setTime(time)
    assert obj.time==before
    initial=audio_server.getNumberOfStreams()
    with pytest.raises((ValueError,OverflowError)):
        factory(1,time)
    assert audio_server.getNumberOfStreams()==initial


@pytest.mark.parametrize('value',[float('nan'),float('inf'),-float('inf'),1e300])
def test_sig_nonfinite_values_remain_signal_data(audio_server, value):
    obj=pyo.Sig_base(value)
    actual=obj._getStream().getValue()
    if math.isnan(value):
        assert math.isnan(actual)
    else:
        assert math.isinf(actual)
    assert obj.value==value or math.isnan(obj.value)


def test_sigto_invalid_live_duration_is_immediate(audio_server):
    duration=pyo.Sig(float('nan'))
    obj=pyo.SigTo_base(1,duration[0],0).play()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue()==1
        duration.value=.01
        obj.value=0
        audio_server.process()
        assert obj._getStream().getValue()<1
    finally:
        audio_server.stop()


def test_sigto_time_edit_does_not_restart_unchanged_target(audio_server):
    obj=pyo.SigTo_base(1,.1,0).play()
    audio_server.start()
    try:
        audio_server.process()
        obj.time=0
        audio_server.process()
        assert obj._getStream().getValue()<.5
    finally:
        audio_server.stop()


@pytest.mark.parametrize('bad',[None,object(),[],pyo.Sig_base])
def test_varport_invalid_value_keeps_target(audio_server, bad):
    obj=pyo.VarPort_base(.4)
    before=obj.value
    with pytest.raises((TypeError,ValueError,AttributeError)):
        obj.setValue(bad)
    assert obj.value==before


def test_varport_callback_before_arithmetic_and_next_block_retarget(audio_server):
    events=[]
    obj=None
    def second():
        events.append('second')
    def first():
        events.append(obj._getStream().getValue())
        obj.setValue(-.4)
        obj.setTime(.002)
        obj.setFunction(second)
        obj.mul=2
        obj.add=.3
    obj=pyo.VarPort_base(.8,callable=first,mul=.7,add=.01).play()
    audio_server.start()
    try:
        audio_server.process()
        assert events==[pytest.approx(.8)]
        assert obj._getStream().getValue()==pytest.approx(1.9)
        audio_server.process()
        assert obj._getStream().getValue()<1.9
        for block in range(12):
            audio_server.process()
        assert events[-1]=='second'
    finally:
        audio_server.stop()


def test_varport_callback_argument_cycle_and_snapshot(audio_server):
    initial=audio_server.getNumberOfStreams()
    holder={}
    seen=[]
    class Callback:
        def __call__(self,arg):
            assert arg is holder
            seen.append(arg['port']._getStream().getValue())
            arg['port'].setFunction(lambda arg:None)
            gc.collect()
    callback=Callback()
    obj=pyo.VarPort_base(.5,callable=callback,arg=holder).play()
    holder['port']=obj
    del callback
    audio_server.start()
    try:
        audio_server.process()
        assert seen==[pytest.approx(.5)]
    finally:
        audio_server.stop()
    stream=obj._getStream()
    del obj,holder
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial
    with pytest.raises(RuntimeError):
        stream.getValue()


def test_varport_invalid_callback_rejected_cleanly(audio_server):
    obj=pyo.VarPort_base(1)
    old=obj.function
    for value in [None,object(),1]:
        with pytest.raises(TypeError):
            obj.setFunction(value)
        assert obj.function is old
    with pytest.raises(TypeError):
        pyo.VarPort_base(1,callable=object())


def test_varport_callback_error_is_reported_and_arithmetic_finishes(audio_server, capsys):
    def fail():
        raise ValueError('signal callback test')
    obj=pyo.VarPort_base(.5,callable=fail,mul=2,add=.1).play()
    audio_server.start()
    try:
        audio_server.process()
        assert obj._getStream().getValue()==pytest.approx(1.1)
        assert 'signal callback test' in capsys.readouterr().err
        audio_server.process()
        assert 'signal callback test' not in capsys.readouterr().err
    finally:
        audio_server.stop()
