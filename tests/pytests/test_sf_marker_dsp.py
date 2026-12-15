"""Marker-player behavior, prepared storage, file bounds and producer/view ownership."""
import gc
import math

import pytest
import pyo
from sf_marker_fixture import marker_wav


@pytest.fixture
def marker_path(tmp_path):
    path=tmp_path/'markers.wav'
    marker_wav(path)
    return str(path)


PRODUCERS=[pyo.SfMarkerShuffler_base,pyo.SfMarkerLooper_base]
PAIRS=[(pyo.SfMarkerShuffler_base,pyo.SfMarkerShuffle_base),
       (pyo.SfMarkerLooper_base,pyo.SfMarkerLoop_base)]


@pytest.mark.parametrize('producer',PRODUCERS)
def test_markers_and_checked_speed(audio_server, marker_path, producer):
    obj=producer(marker_path)
    assert obj.getMarkers()==[0,256,768,1280,1792]
    assert obj.getChannels()==2
    source=pyo.Sig(.5)
    obj.speed=source[0]
    assert obj.speed is source[0]
    for value in [object(),float('nan'),float('inf'),1e300]:
        with pytest.raises((ValueError,TypeError,AttributeError,OverflowError,MemoryError)):
            obj.speed=value
        assert obj.speed is source[0]
    with pytest.raises(TypeError):
        del obj.speed
    audio_server.beginResamplingBlock(-2)
    short=pyo.Sig(.4)
    audio_server.endResamplingBlock()
    with pytest.raises((TypeError,ValueError)):
        obj.setSpeed(short[0])
    assert obj.speed is source[0]
    for field in ['server','stream']:
        with pytest.raises((TypeError,AttributeError)):
            setattr(obj,field,None)


@pytest.mark.parametrize('producer',PRODUCERS)
@pytest.mark.parametrize('mode',[-1,5,None,1<<80])
def test_invalid_interpolation_does_not_break_player(audio_server, marker_path, producer, mode):
    obj=producer(marker_path).play()
    with pytest.raises((TypeError,ValueError,OverflowError)):
        obj.setInterp(mode)
    obj.setInterp(4)
    audio_server.start()
    try:
        audio_server.process()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('dist',[-1,10,None,1<<80])
def test_invalid_distribution_and_parameter(audio_server, marker_path, dist):
    obj=pyo.SfMarkerShuffler_base(marker_path)
    with pytest.raises((ValueError,TypeError,OverflowError)):
        obj.setRandomType(dist)
    for parameter in [float('nan'),float('inf')]:
        with pytest.raises((ValueError,OverflowError)):
            obj.setRandomType(0,parameter)
    obj.setRandomType(9,.5)


@pytest.mark.parametrize('producer,view',PAIRS)
@pytest.mark.parametrize('channel',[-1,2,1<<80])
def test_invalid_channel_and_wrong_producer(audio_server, marker_path, producer, view, channel):
    obj=producer(marker_path)
    initial=audio_server.getNumberOfStreams()
    with pytest.raises((ValueError,TypeError,OverflowError)):
        view(obj,channel)
    with pytest.raises(TypeError):
        view(object())
    assert audio_server.getNumberOfStreams()==initial


@pytest.mark.parametrize('producer,view',PAIRS)
@pytest.mark.parametrize('parameter',['mul','add'])
def test_channel_cycles_release_producer_and_detach_stream(audio_server, marker_path, producer, view, parameter):
    initial=audio_server.getNumberOfStreams()
    obj=producer(marker_path)
    channel=view(obj).play()
    stream=channel._getStream()
    setattr(channel,parameter,channel)
    del obj,channel
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial
    with pytest.raises(RuntimeError):
        stream.getValue()


@pytest.mark.parametrize('producer,view',PAIRS)
def test_speed_self_cycle(audio_server, marker_path, producer, view):
    initial=audio_server.getNumberOfStreams()
    obj=producer(marker_path)
    channel=view(obj)
    obj.speed=channel
    stream=obj._getStream()
    del obj,channel
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial
    assert not stream.isPlaying()


@pytest.mark.parametrize('producer,view',PAIRS)
def test_retained_producer_and_reverse_pause_forward(audio_server, marker_path, producer, view):
    initial=audio_server.getNumberOfStreams()
    obj=producer(marker_path,-1).play()
    channel=view(obj).play()
    del obj
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial+2
    obj=channel.mainPlayer
    audio_server.start()
    try:
        for speed in [-1,0,1,4,-4,0,2,0,0.5]:
            obj.speed=speed
            for block in range(5):
                audio_server.process()
                assert math.isfinite(channel._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('producer',PRODUCERS)
@pytest.mark.parametrize('cues',[(),(0,0,256,256,2048),(768,256),(4096,)])
def test_missing_duplicate_and_invalid_cues(audio_server, tmp_path, producer, cues):
    path=tmp_path/'cues.wav'
    marker_wav(path,cues=cues)
    initial=audio_server.getNumberOfStreams()
    if cues in [(768,256),(4096,)]:
        with pytest.raises((ValueError,OSError)):
            producer(str(path))
        assert audio_server.getNumberOfStreams()==initial
    else:
        obj=producer(str(path)).play()
        assert obj.getMarkers()==([0] if not cues else [0,256])
        audio_server.start()
        try:
            audio_server.process()
        finally:
            audio_server.stop()


@pytest.mark.parametrize('producer,view',PAIRS)
def test_tiny_file_reverse_and_high_speed(audio_server, tmp_path, producer, view):
    path=tmp_path/'tiny.wav'
    marker_wav(path,frames=4,cues=())
    obj=producer(str(path),-3).play()
    channel=view(obj).play()
    audio_server.start()
    try:
        for speed in [-3,0,3,1,-1]:
            obj.setSpeed(speed)
            for block in range(3):
                audio_server.process()
                assert math.isfinite(channel._getStream().getValue())
    finally:
        audio_server.stop()


@pytest.mark.parametrize('producer',PRODUCERS)
def test_failed_constructor_registry_cleanup(audio_server, marker_path, tmp_path, producer):
    initial=audio_server.getNumberOfStreams()
    for factory in [lambda:producer(str(tmp_path/'missing.wav')),lambda:producer(marker_path,object()),
                    lambda:producer(marker_path,interp=99)]:
        with pytest.raises((OSError,ValueError,TypeError,AttributeError)):
            factory()
    gc.collect()
    assert audio_server.getNumberOfStreams()==initial


def test_looper_mark_property_and_bad_live_controls(audio_server, marker_path):
    obj=pyo.SfMarkerLooper_base(marker_path).play()
    mark=pyo.Sig(1)
    obj.mark=mark[0]
    assert obj.mark is mark[0]
    for bad in [object(),float('nan'),float('inf')]:
        with pytest.raises((TypeError,ValueError,AttributeError)):
            obj.mark=bad
        assert obj.mark is mark[0]
    speed=pyo.Sig(float('nan'))
    obj.speed=speed[0]
    channel=pyo.SfMarkerLoop_base(obj).play()
    audio_server.start()
    try:
        audio_server.process()
        assert channel._getStream().getValue()==0
        speed.value=1
        mark.value=float('inf')
        audio_server.process()
        assert math.isfinite(channel._getStream().getValue())
    finally:
        audio_server.stop()
