"""Remaining PV algorithms: processing, live preparation and retained descriptors."""
import gc
import math
import weakref

import pytest
import pyo
from pyo.lib import _core as native

NAMES=['PVAddSynth','PVTranspose','PVGate','PVCross','PVMult','PVMorph','PVFilter','PVDelay',
       'PVBuffer','PVShift','PVAmpMod','PVFreqMod','PVBufLoops','PVBufTabLoops','PVMix']
TWO={'PVCross','PVMult','PVMorph','PVMix'}


def process(server,blocks=1):
    server.start()
    try:
        for _ in range(blocks):server.process()
    finally:server.stop()


def graph(name,analysis,other,table,index):
    args=[analysis]
    if name in TWO:args.append(other)
    if name in {'PVFilter','PVBufTabLoops'}:args.append(table)
    if name=='PVDelay':args.extend([table,table])
    if name=='PVBuffer':args.append(index)
    kwargs={}
    if name in {'PVBuffer','PVBufLoops','PVBufTabLoops'}:kwargs['length']=.005
    if name=='PVDelay':kwargs['maxdelay']=.005
    if name=='PVAddSynth':kwargs.update(num=5,first=0,inc=1)
    obj=getattr(pyo,name)(*args,**kwargs)
    output=obj if name=='PVAddSynth' else pyo.PVSynth(obj)
    return obj,output


@pytest.mark.parametrize('name',NAMES)
def test_live_resize_preserves_descriptor_and_recovers_after_shape_mismatch(audio_server,name):
    source=pyo.Sine(371,mul=.2)
    analysis=pyo.PVAnal(source,size=32,overlaps=4)
    other=pyo.PVAnal(source,size=32,overlaps=4)
    table=pyo.DataTable(17,init=[.3]*17)
    index=pyo.Sig(.3)
    obj,output=graph(name,analysis,other,table,index)
    descriptor=None if name=='PVAddSynth' else obj[0]._getPVStream()
    process(audio_server,4)
    assert math.isfinite(output.get())
    analysis.setSize(64)
    if name in TWO:
        process(audio_server)
        other.setSize(64)
    process(audio_server,4)
    assert math.isfinite(output.get())
    analysis.setOverlaps(8)
    if name in TWO:other.setOverlaps(8)
    process(audio_server,4)
    if descriptor is not None:assert obj[0]._getPVStream() is descriptor
    assert math.isfinite(output.get())
    obj[0].setInput(other[0])
    if name in TWO:obj[0].setInput2(analysis[0])
    process(audio_server,2)
    assert math.isfinite(output.get())


@pytest.mark.parametrize('name',NAMES)
def test_invalid_sources_and_constructor_controls_leave_registry_unchanged(audio_server,name):
    source=pyo.Sine(371)
    analysis=pyo.PVAnal(source,size=32,overlaps=4)
    other=pyo.PVAnal(source,size=32,overlaps=4)
    table=pyo.DataTable(17,init=[.3]*17)
    index=pyo.Sig(.3)
    obj,output=graph(name,analysis,other,table,index)
    count=audio_server.getNumberOfStreams()
    with pytest.raises((TypeError,ValueError,AttributeError)):obj[0].setInput(object())
    assert audio_server.getNumberOfStreams()==count
    with pytest.raises((TypeError,ValueError,AttributeError)):getattr(native,name+'_base')(object())
    gc.collect()
    assert audio_server.getNumberOfStreams()==count
    for identity in ['server','stream']+([] if name=='PVAddSynth' else ['pv_stream']):
        with pytest.raises((TypeError,AttributeError)):setattr(obj[0],identity,None)
    process(audio_server,2)
    assert math.isfinite(output.get())


@pytest.mark.parametrize('name',NAMES)
def test_feedback_cycles_collect_and_detach_audio_streams(audio_server,name):
    source=pyo.Sine(371)
    analysis=pyo.PVAnal(source,size=32,overlaps=4)
    other=pyo.PVAnal(source,size=32,overlaps=4)
    table=pyo.DataTable(17,init=[.3]*17)
    index=pyo.Sig(.3)
    initial=audio_server.getNumberOfStreams()
    obj,output=graph(name,analysis,other,table,index)
    schedule=obj[0]._getStream()
    if name=='PVAddSynth':obj[0].mul=obj[0]
    else:obj[0].input=obj[0]
    del obj,output
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial
    assert not schedule.isPlaying()
    with pytest.raises(RuntimeError):schedule.getValue()


@pytest.mark.parametrize('name',[n for n in NAMES if n!='PVAddSynth'])
def test_output_descriptor_and_consumer_retain_producers(audio_server,name):
    source=pyo.Sine(371,mul=.2)
    analysis=pyo.PVAnal(source,size=32,overlaps=4)
    table=pyo.DataTable(17,init=[.3]*17)
    index=pyo.Sig(.3)
    obj,output=graph(name,analysis,analysis,table,index)
    descriptor=obj[0]._getPVStream()
    schedule=obj[0]._getStream()
    del obj,analysis,source,table,index
    gc.collect()
    process(audio_server,3)
    assert schedule.isPlaying() and math.isfinite(output.get())
    del output
    gc.collect()
    assert schedule.isPlaying()
    del descriptor
    gc.collect()
    assert not schedule.isPlaying()


@pytest.mark.parametrize('name,parameter',[
    ('PVAddSynth','pitch'),('PVTranspose','transpo'),('PVGate','thresh'),('PVGate','damp'),
    ('PVCross','fade'),('PVMorph','fade'),('PVFilter','gain'),('PVBuffer','pitch'),
    ('PVShift','shift'),('PVAmpMod','basefreq'),('PVAmpMod','spread'),
    ('PVFreqMod','basefreq'),('PVFreqMod','spread'),('PVFreqMod','depth'),
    ('PVBufLoops','low'),('PVBufLoops','high')])
def test_scalar_audio_control_validation_and_retention(audio_server,name,parameter):
    source=pyo.Sine(371,mul=.2)
    analysis=pyo.PVAnal(source,size=32,overlaps=4)
    table=pyo.DataTable(17,init=[.3]*17)
    index=pyo.Sig(.3)
    obj,output=graph(name,analysis,analysis,table,index)
    low=obj[0]
    previous=getattr(low,parameter)
    for invalid in [None,object(),float('nan'),float('inf')]:
        with pytest.raises((TypeError,ValueError,AttributeError)):setattr(low,parameter,invalid)
        assert getattr(low,parameter)==previous
    control=pyo.Sig(.2)
    setattr(low,parameter,control[0])
    assert getattr(low,parameter) is control[0]
    del control
    gc.collect()
    process(audio_server,3)
    assert math.isfinite(output.get())


@pytest.mark.parametrize('name,parameter',[('PVFilter','table'),('PVDelay','deltable'),
                                           ('PVDelay','feedtable'),('PVBufTabLoops','speed')])
def test_table_owner_replacement_and_live_length_changes(audio_server,name,parameter):
    source=pyo.Sine(371,mul=.2)
    analysis=pyo.PVAnal(source,size=32,overlaps=4)
    table=pyo.DataTable(17,init=[.3]*17)
    index=pyo.Sig(.3)
    obj,output=graph(name,analysis,analysis,table,index)
    class TableProvider:
        def __init__(self):self.table=pyo.DataTable(5,init=[.2]*5)
        def getTableStream(self):return self.table[0].getTableStream()
        def replace(self,values):self.table.replace(values)
    replacement=TableProvider()
    reference=weakref.ref(replacement)
    setattr(obj[0],parameter,replacement)
    assert getattr(obj[0],parameter) is replacement
    replacement.replace([.1]*9)
    del replacement,table
    gc.collect()
    process(audio_server,3)
    assert math.isfinite(output.get())
    assert reference() is not None
    with pytest.raises((TypeError,AttributeError)):setattr(obj[0],parameter,object())


@pytest.mark.parametrize('name',['PVAddSynth','PVDelay','PVBuffer','PVBufLoops','PVBufTabLoops','PVFreqMod'])
@pytest.mark.parametrize('factor',[-2,2])
def test_effective_resampling_snapshots(audio_server,name,factor):
    audio_server.beginResamplingBlock(factor)
    try:
        source=pyo.Sine(371,mul=.2)
        analysis=pyo.PVAnal(source,size=32,overlaps=4)
        table=pyo.DataTable(17,init=[.3]*17)
        index=pyo.Sig(.3)
        obj,output=graph(name,analysis,analysis,table,index)
    finally:audio_server.endResamplingBlock()
    process(audio_server,4)
    assert math.isfinite(output.get())


def test_buffer_endpoint_invalid_remapping_and_finite_wraps(audio_server):
    source=pyo.Sine(371,mul=.2)
    analysis=pyo.PVAnal(source,size=32,overlaps=4)
    index=pyo.Sig(1)
    table=pyo.DataTable(17,init=[float('nan')]*17)
    nodes=[pyo.PVBuffer(analysis,index,length=.005),pyo.PVTranspose(analysis,transpo=-1),
           pyo.PVBufTabLoops(analysis,table,length=.005),pyo.PVShift(analysis,shift=1e20),
           pyo.PVAmpMod(analysis,basefreq=1e20,spread=1e20)]
    outputs=[pyo.PVSynth(node) for node in nodes]
    process(audio_server,6)
    assert all(math.isfinite(output.get()) for output in outputs)
    buffer=nodes[0]
    for length in [0,-1,float('nan'),float('inf'),1e100]:
        with pytest.raises(ValueError):buffer.setLength(length)
    process(audio_server)
    assert math.isfinite(outputs[0].get())
