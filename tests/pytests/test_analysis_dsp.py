"""Numerical behavior, arithmetic, scheduling and ownership for migrated analysis objects."""
import gc

import pytest
import pyo


CASES = [('Follower_base', ()), ('Follower2_base', ()), ('ZCross_base', ()),
         ('Yin_base', (.2, 40, 5000, 1000, 128)), ('Centroid_base', (128,)),
         ('AttackDetector_base', ()), ('PeakAmp_base', ()), ('RMS_base', ())]


@pytest.mark.parametrize('name,args', CASES)
def test_adapter_lifetime_and_native_arithmetic(audio_server, name, args):
    source = pyo.Sig(.5)
    count = audio_server.getNumberOfStreams()
    obj = getattr(pyo, name)(source[0], *args)
    schedule = obj._getStream()
    obj.mul = 2
    obj.add = .1
    assert obj.mul == 2 and obj.add == pytest.approx(.1)
    control = pyo.Sig(.3)
    obj.setMul(control[0])
    obj.setAdd(control[0])
    assert obj.mul is control[0] and obj.add is control[0]
    obj.setDiv(control[0])
    obj.setSub(control[0])
    obj.play()
    audio_server.start()
    audio_server.process()
    obj.stop()
    assert not schedule.isPlaying()
    obj.play(dur=.01, delay=.01)
    del obj
    gc.collect()
    assert not schedule.isPlaying()
    # The newly created control remains registered, the processor does not.
    assert audio_server.getNumberOfStreams() == count + 1


@pytest.mark.parametrize('name,args', CASES)
def test_bad_input_has_no_registration_leak(audio_server, name, args):
    count = audio_server.getNumberOfStreams()
    for bad in [None, object(), 1]:
        with pytest.raises((TypeError, AttributeError, ValueError)):
            getattr(pyo, name)(bad, *args)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count


@pytest.mark.parametrize('name', ['PeakAmp_base', 'RMS_base'])
def test_raw_meter_value_precedes_arithmetic(audio_server, name):
    source = pyo.Sig(-.5)
    obj = getattr(pyo, name)(source[0], mul=3, add=2)
    obj.play()
    audio_server.start()
    audio_server.process()
    assert obj.getValue() == pytest.approx(.5)
    audio_server.process()
    assert obj._getStream().getValue() == pytest.approx(3.5)


@pytest.mark.parametrize('name,args', CASES)
def test_source_cycle_collection(audio_server, name, args):
    count = audio_server.getNumberOfStreams()
    source = pyo.Sig(.5)
    obj = getattr(pyo, name)(source[0], *args)
    source[0].setMul(obj)
    del source, obj
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
