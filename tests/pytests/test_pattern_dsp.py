"""Native pattern-module timing and safe Python event callback ownership."""
import __main__
import gc
import weakref

import pytest
import pyo


def process(server, blocks=1):
    server.start()
    try:
        for _ in range(blocks):server.process()
    finally:
        server.stop()


def test_callback_mutations_keep_original_current_block_semantics():
    server = pyo.Server(sr=8000,buffersize=7,audio='manual').boot()
    events = []
    block = 0
    argument = ('one','two')
    def first(arg):
        events.append(('first',block,arg))
        timer.setFunction(second)
        timer.setArg('changed')
        timer.setTime(1)
        timer.stop()
    def second(arg):events.append(('second',block,arg))
    def after(arg):
        events.append(('after',block,arg))
        later.play()
    timer = pyo.Pattern_base(first,0,argument).play()
    later = pyo.CallAfter_base(after,0,argument).play()
    server.start()
    try:
        for block in range(3):
            if block == 1:timer.play()
            server.process()
    finally:
        server.stop();server.shutdown()
    assert events == [('first',0,argument)] + [('second',0,'changed')]*6 + [
        ('after',0,argument),('second',1,'changed'),('after',1,argument),('after',2,argument)]


@pytest.mark.parametrize('constructor', [pyo.Pattern_base,pyo.CallAfter_base,pyo.CallAlways_base])
def test_base_objects_are_inactive_and_keep_argument_owned(audio_server,constructor):
    class Payload:pass
    value = Payload()
    reference = weakref.ref(value)
    received = []
    obj = constructor(lambda arg:received.append(arg),**({'time':0} if constructor != pyo.CallAlways_base else {}),arg=value)
    del value
    gc.collect()
    process(audio_server)
    assert not received and not obj._getStream().isPlaying()
    assert reference() is not None
    obj.play()
    process(audio_server)
    assert received and received[0] is reference()
    received.clear()
    obj.setArg(None)
    gc.collect()
    assert reference() is None


@pytest.mark.parametrize('kind',['pattern','score'])
def test_active_source_is_pinned_during_callback_replacement(audio_server,kind):
    old_source = pyo.Sig(0)[0]
    old_stream = old_source._getStream()
    calls = []
    replacement = pyo.Sig(1)[0]
    if kind == 'pattern':
        def callback():
            calls.append(1)
            if len(calls) == 1:
                obj.setTime(1)
                gc.collect()
                assert old_stream.getValue() == 0
        obj = pyo.Pattern_base(callback,old_source).play()
    else:
        def callback():
            calls.append(1)
            obj.setInput(replacement)
            gc.collect()
            assert old_stream.getValue() == 0
        setattr(__main__,'pattern_pin_0',callback)
        obj = pyo.Score_base(old_source,'pattern_pin_').play()
    del old_source
    try:
        process(audio_server)
        assert len(calls) == (512 if kind == 'pattern' else 1)
        with pytest.raises(RuntimeError):old_stream.getValue()
    finally:
        if kind == 'score':delattr(__main__,'pattern_pin_0')


def test_replacing_current_callable_keeps_it_alive_until_return(audio_server):
    calls = []
    class Callback:
        def __call__(self):
            obj.setFunction(lambda:calls.append('new'))
            gc.collect()
            assert reference() is self
            calls.append('old')
    callback = Callback()
    reference = weakref.ref(callback)
    obj = pyo.Pattern_base(callback,0).play()
    del callback
    process(audio_server)
    assert calls == ['old'] + ['new']*511
    gc.collect()
    assert reference() is None


@pytest.mark.parametrize('kind',['pattern','score','after','always'])
def test_callback_can_drop_last_owner_and_reject_recursive_rendering(audio_server,kind):
    owners = []
    calls = []
    def callback():
        with pytest.raises(RuntimeError):audio_server.process()
        owners.clear()
        gc.collect()
        calls.append(1)
    source = pyo.Sig(0)
    if kind == 'pattern':obj = pyo.Pattern_base(callback,1)
    elif kind == 'score':
        setattr(__main__,'pattern_drop_0',callback)
        obj = pyo.Score_base(source[0],'pattern_drop_')
    elif kind == 'after':obj = pyo.CallAfter_base(callback,0)
    else:obj = pyo.CallAlways_base(callback)
    obj.play();stream = obj._getStream();owners.append(obj)
    del obj
    try:
        process(audio_server)
        assert calls == [1]
        with pytest.raises(RuntimeError):stream.getValue()
    finally:
        if kind == 'score':delattr(__main__,'pattern_drop_0')


@pytest.mark.parametrize('kind',['pattern','score','after','always'])
def test_callback_cycles_are_collected_and_streams_detach(audio_server,kind):
    source = pyo.Sig(0)
    count = audio_server.getNumberOfStreams()
    class Callback:
        def __call__(self,*args):pass
    callback = Callback()
    reference = weakref.ref(callback)
    if kind == 'pattern':obj = pyo.Pattern_base(callback)
    elif kind == 'score':
        # Score owns a provider which closes the cycle, while name dispatch stays in __main__.
        class Provider:
            def _getStream(self):return source[0]._getStream()
        callback = Provider();reference = weakref.ref(callback)
        obj = pyo.Score_base(callback)
    elif kind == 'after':obj = pyo.CallAfter_base(callback)
    else:obj = pyo.CallAlways_base(callback)
    callback.owner = obj
    if kind != 'score':obj.setArg(obj)
    stream = obj._getStream()
    del callback,obj
    gc.collect()
    assert reference() is None
    assert audio_server.getNumberOfStreams() == count
    with pytest.raises(RuntimeError):stream.getValue()


@pytest.mark.parametrize('kind',['pattern','score','after','always'])
def test_callback_exceptions_do_not_leave_pending_errors(audio_server,kind,capsys):
    calls = []
    def callback():
        calls.append(1)
        if len(calls) == 1:raise RuntimeError('pattern callback failure')
    source = pyo.Sig(0)
    if kind == 'pattern':obj = pyo.Pattern_base(callback,0).play()
    elif kind == 'score':
        setattr(__main__,'pattern_error_0',callback)
        setattr(__main__,'pattern_error_1',callback)
        obj = pyo.Score_base(source[0],'pattern_error_').play()
    elif kind == 'after':obj = pyo.CallAfter_base(callback,0).play()
    else:obj = pyo.CallAlways_base(callback).play()
    try:
        process(audio_server)
        if kind == 'after':obj.play()
        if kind == 'score':source.value=1
        process(audio_server)
        assert len(calls) >= 2
        assert 'pattern callback failure' in capsys.readouterr().err
    finally:
        if kind == 'score':
            delattr(__main__,'pattern_error_0');delattr(__main__,'pattern_error_1')


@pytest.mark.parametrize('factor',[-2,2])
def test_effective_configuration_and_retained_time_source(audio_server,factor):
    audio_server.beginResamplingBlock(factor)
    try:
        interval = pyo.Sig(1)
        source = pyo.Sig(0)
        calls = []
        timer = pyo.Pattern_base(lambda:calls.append('pattern'),interval[0]).play()
        after = pyo.CallAfter_base(lambda:calls.append('after'),0).play()
        always = pyo.CallAlways_base(lambda:calls.append('always')).play()
        setattr(__main__,'pattern_resample_0',lambda:calls.append('score'))
        score = pyo.Score_base(source[0],'pattern_resample_').play()
    finally:
        audio_server.endResamplingBlock()
    audio_server.beginResamplingBlock(-4)
    try:short = pyo.Sig(1)
    finally:audio_server.endResamplingBlock()
    with pytest.raises((TypeError,ValueError)):timer.setTime(short[0])
    with pytest.raises((TypeError,ValueError)):score.setInput(short[0])
    del interval,source
    gc.collect()
    try:
        process(audio_server,3)
        assert calls.count('pattern') == 1
        assert calls.count('after') == 1
        assert calls.count('score') == 1
        assert calls.count('always') >= 1
    finally:delattr(__main__,'pattern_resample_0')


@pytest.mark.parametrize('constructor,args',[
    (pyo.Pattern_base,(object(),)),(pyo.Pattern_base,(lambda:None,object())),
    (pyo.Pattern_base,(lambda:None,float('nan'))),
    (pyo.CallAfter_base,(object(),)),(pyo.CallAfter_base,(lambda:None,float('inf'))),
    (pyo.CallAlways_base,(None,)),(pyo.Score_base,(object(),)),
    (pyo.Score_base,(None,)),
])
def test_invalid_constructors_leave_registry_unchanged(audio_server,constructor,args):
    count = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError,ValueError,AttributeError)):constructor(*args)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


def test_properties_and_invalid_interval_rollback(audio_server):
    obj = pyo.Pattern_base(lambda:None,.1)
    assert obj.time == .1
    for invalid in [None,object(),float('nan'),float('inf'),1e100]:
        with pytest.raises((TypeError,ValueError,AttributeError)):obj.time=invalid
        assert obj.time == .1
    with pytest.raises(TypeError):del obj.time
    with pytest.raises(TypeError):obj.setFunction(None)
    for name in ['server','stream']:
        with pytest.raises((TypeError,AttributeError)):setattr(obj,name,None)
    after = pyo.CallAfter_base(lambda:None)
    for invalid in [None,object(),float('nan'),float('inf'),1e100]:
        with pytest.raises((TypeError,ValueError)):after.setTime(invalid)


def test_facade_activation_and_broadcasting(audio_server):
    calls = []
    timer = pyo.Pattern(lambda arg:calls.append(arg),time=[1,2],arg=['a','b'])
    after = pyo.CallAfter(lambda arg:calls.append(arg),time=0,arg='after')
    always = pyo.CallAlways(lambda:calls.append('always'))
    process(audio_server)
    assert calls == ['after','always']
    assert len(timer) == 2
    timer.play()
    process(audio_server)
    assert calls[-3:] == ['a','b','always']
    timer.setArg(('tuple',1))
    timer.setFunction(lambda arg:calls.append(arg))
    timer.play()
    process(audio_server)
    assert calls[-3:] == [('tuple',1),('tuple',1),'always']
