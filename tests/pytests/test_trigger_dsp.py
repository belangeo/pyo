"""Trigger timing behavior, completion ownership and legacy interoperability."""
import gc
import math

import pytest
import pyo
from pyo.lib import _core as native


@pytest.mark.parametrize('time', [0, -1, math.inf, math.nan])
def test_invalid_metro_period(audio_server, time):
    count = audio_server.getNumberOfStreams()
    with pytest.raises(ValueError):
        native.Metro_base(time)
    gc.collect()
    assert audio_server.getNumberOfStreams() == count
    metro = pyo.Metro(.1)
    with pytest.raises(ValueError):
        metro.time = time
    assert metro.time == .1
    assert metro[0].time == .1
    with pytest.raises(ValueError):
        pyo.Metro(time)


@pytest.mark.parametrize('poly', [0, -1, 2**32])
def test_invalid_polyphony(audio_server, poly):
    with pytest.raises((ValueError, OverflowError)):
        pyo.Metro(poly=poly)


@pytest.mark.parametrize('offset', [-.1, 1, math.nan, math.inf])
def test_invalid_offset(audio_server, offset):
    with pytest.raises(ValueError):
        native.Metro_base(.1, offset)


def test_setters_keep_valid_connections(audio_server):
    source = pyo.Sig(0)
    table = pyo.DataTable(4, init=[.2, 1, .5, 0])
    env = pyo.TrigEnv(source, table, dur=.1)
    old_table = env[0].getTable()
    for bad in [None, object(), source[0]]:
        with pytest.raises((TypeError, AttributeError)):
            env[0].setTable(bad)
        assert env[0].getTable() is old_table
    for bad in [math.inf, math.nan]:
        with pytest.raises(ValueError):
            env.dur = bad
        assert env.dur == .1 and env[0].dur == .1
    for bad in [-1, 5, 2**40]:
        with pytest.raises((ValueError, OverflowError)):
            env.interp = bad
        assert env.interp == 2
    env[0].setInterp(0)
    audio_server.start()
    audio_server.process()


def test_completion_owner_and_gc(audio_server):
    source = pyo.Sig(0)
    table = pyo.DataTable(4)
    before = audio_server.getNumberOfStreams()
    env = native.TrigEnv_base(source[0], table[0])
    raw = env._getTriggerStream()
    schedule = env._getStream()
    del env
    gc.collect()
    assert audio_server.getNumberOfStreams() == before + 1
    del raw
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    assert not schedule.isPlaying()


def test_multiple_completion_views_and_legacy_consumers(audio_server):
    source = pyo.Metro(.00031).play()
    table = pyo.DataTable(4, init=[.2, 1, .5, 0])
    env = pyo.TrigEnv(source, table, dur=.00013, mul=3, add=.2)
    second_view = pyo.Dummy([native.TriggerDummy_base(env[0])])
    chained = pyo.TrigEnv(env['trig'], table, dur=.00007)
    counts = []
    callback = pyo.TrigFunc(env['trig'], lambda: counts.append(1))
    random = pyo.TrigRand(env['trig'], min=100, max=200)
    views = [env['trig'], second_view, chained]
    frames = audio_server.getBufferSize()
    tables = [pyo.DataTable(frames * 4) for _ in views]
    rec = [pyo.TableRec(v, t, fadetime=0).play() for v, t in zip(views, tables)]
    audio_server.start()
    for _ in range(4):
        audio_server.process()
    pulses = tables[0].getTable()
    assert pulses == tables[1].getTable()
    assert set(pulses) == {0, 1}
    assert sum(pulses) == len(counts) > 1
    assert max(tables[2].getTable()) > 0
    assert 100 <= random.get() <= 200


def test_trigger_views_retain_graph(audio_server):
    before = audio_server.getNumberOfStreams()
    source = pyo.Metro(.001).play()
    table = pyo.DataTable(4, init=[0, 1, .5, 0])
    env = pyo.TrigEnv(source, table, dur=.0003)
    view = env['trig']
    del env, table, source
    gc.collect()
    audio_server.start()
    audio_server.process()
    assert view[0]._getStream().isPlaying()
    del view
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


def test_short_control_proxies_are_rejected(audio_server):
    audio_server.beginResamplingBlock(-2)
    short = pyo.Sig(.1)
    audio_server.endResamplingBlock()
    for construct in [lambda: pyo.Metro(short, poly=2),
                      lambda: pyo.TrigEnv(short, pyo.DataTable(4)),
                      lambda: pyo.TrigEnv(pyo.Sig(0), pyo.DataTable(4), dur=short)]:
        with pytest.raises((ValueError, TypeError)):
            construct()


def test_inactive_metro_and_stop_completion(audio_server):
    metro = pyo.Metro(.0002)
    assert not metro.isPlaying()
    table = pyo.DataTable(4, init=[1, .5, .2, 0])
    env = pyo.TrigEnv(metro, table, dur=.0001)
    audio_server.start()
    audio_server.process()
    assert env.get() == 0
    metro.play()
    audio_server.process()
    env.stop()
    assert env[0]._getStream().getValue() == 0
    env.play()
    audio_server.process()


def test_input_fade_keeps_exact_unit_predicate(audio_server):
    old, new = pyo.Sig(0), pyo.Sig(1)
    table = pyo.DataTable(4, init=[2, 2, 2, 2])
    env = pyo.TrigEnv(old, table, dur=.01)
    frames = audio_server.getBufferSize()
    recorded = pyo.DataTable(frames)
    rec = pyo.TableRec(env, recorded, fadetime=0).play()
    env.setInput(new, fadetime=.005)
    audio_server.start()
    audio_server.process()
    data = recorded.getTable()
    assert data[:200] == [0] * 200
    assert data[300:] == [2] * (frames - 300)
    assert env.input is new


@pytest.mark.parametrize('stop_kind', ['immediate', 'wait', 'duration'])
def test_stopped_completion_does_not_replay(audio_server, stop_kind):
    # Make an envelope end during a block. Keep its completion view running
    # independently so a stale raw event would be observable after a stop.
    source = pyo.Metro(.1).play()
    table = pyo.DataTable(4, init=[1, .5, .2, 0])
    env = pyo.TrigEnv(source, table, dur=.00013)
    view = pyo.Dummy([native.TriggerDummy_base(env[0])])
    frames = audio_server.getBufferSize()
    recorded = pyo.DataTable(frames)
    rec = pyo.TableRec(view, recorded, fadetime=0)
    if stop_kind == 'duration':
        env[0].play(dur=.00001)
    elif stop_kind == 'wait':
        env[0].stop(wait=.00001)
    audio_server.start()
    audio_server.process()
    if stop_kind == 'immediate':
        env[0].stop()
    assert not env[0]._getStream().isPlaying()
    rec.play()
    audio_server.process()
    assert recorded.getTable() == [0] * frames


def test_delayed_metro_preserves_block_scheduling(audio_server):
    frames = audio_server.getBufferSize()
    block_time = frames / audio_server.getSamplingRate()
    metro = pyo.Metro(.1).play(delay=block_time * 2)
    table = pyo.DataTable(frames * 4)
    rec = pyo.TableRec(metro, table, fadetime=0).play()
    audio_server.start()
    for _ in range(4):
        audio_server.process()
    indices = [i for i, value in enumerate(table.getTable()) if value == 1]
    assert indices == [frames * 2]


def test_failed_control_update_preserves_owner(audio_server):
    control = pyo.Sig(.01)
    metro = pyo.Metro(control, poly=2)
    with pytest.raises(ValueError):
        metro.setTime(math.nan)
    assert metro.time is control
    env = pyo.TrigEnv(metro, pyo.DataTable(4), dur=control)
    with pytest.raises(ValueError):
        env.setDur(math.nan)
    assert env.dur is control
    metro.play()
    del control
    gc.collect()
    audio_server.start()
    audio_server.process()
