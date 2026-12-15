"""Native table ownership, mixed adapters, playback, recording, and buffer views."""
import gc
import math
import weakref

import pytest
import pyo
from pyo.lib import _core as native


@pytest.mark.parametrize('factory', [lambda: pyo.DataTable(16), lambda: pyo.NewTable(16 / 48000),
                                    lambda: pyo.HarmTable([1], size=16),
                                    lambda: pyo.LinTable([(0, 0), (16, 1)], size=16)])
def test_table_buffer_owns_storage(audio_server, factory):
    table = factory()
    base = weakref.ref(table[0]) if hasattr(table[0], '__weakref__') else None
    exporter = table.getBuffer()
    view = memoryview(exporter)
    view[3] = .625
    assert table.get(3) == .625
    del table, exporter
    gc.collect()
    assert view[3] == .625
    view[4] = -.375
    assert view[4] == -.375
    del view
    gc.collect()
    if base:
        assert base() is None


def test_buffer_numpy_lifetime(audio_server):
    numpy = pytest.importorskip('numpy')
    table = pyo.DataTable(8, init=[.25] * 8)
    samples = numpy.asarray(table.getBuffer())
    samples[0] = .75
    assert table.get(0) == .75
    del table
    gc.collect()
    assert samples.tolist() == [.75] + [.25] * 7


@pytest.mark.parametrize('factory', [lambda: pyo.NewTable(16 / 48000),
                                    lambda: pyo.HarmTable([1], size=16),
                                    lambda: pyo.LinTable([(0, 0), (16, 1)], size=16)])
def test_export_blocks_resize(audio_server, factory):
    table = factory()
    view = memoryview(table.getBuffer())
    size = table.getSize()
    with pytest.raises(BufferError):
        table[0].setSize(size * 2)
    assert table.getSize() == size
    assert len(view) == size
    view.release()
    table[0].setSize(size * 2)
    assert table[0].getSize() == size * 2


def test_data_table_replace_and_errors(audio_server):
    table = pyo.DataTable(8, chnls=2, init=[[.25] * 8, [.5] * 8])
    first = memoryview(table.getBuffer(0))
    second = memoryview(table.getBuffer(1))
    table.replace([[.75] * 8, [-.25] * 8])
    assert list(first) == [.75] * 8
    assert list(second) == [-.25] * 8
    table[0].setTable([.5] * 8)
    with pytest.raises(TypeError):
        table[0].setTable([.1] * 3)
    with pytest.raises((TypeError, ValueError)):
        table[0].setTable([object()] * 8)
    assert list(first) == [.5] * 8
    with pytest.raises(BufferError):
        table[0].setData([.1] * 16)
    assert len(first) == 8
    first.release(); second.release()
    with pytest.raises(ValueError):
        native.DataTable_base(0)
    with pytest.raises(ValueError):
        native.DataTable_base(-1)


def test_reader_table_and_trigger_lifetimes(audio_server):
    first = pyo.DataTable(8, init=[.25] * 8)
    second = pyo.NewTable(16 / 48000, init=[.75] * 16)
    reader = pyo.TableRead(first, freq=0, loop=True).play()
    trigger = reader['trig']
    del first
    gc.collect()
    audio_server.start()
    try:
        audio_server.process()
        assert reader.get() == .25
        reader.setTable(second)
        del second
        gc.collect()
        audio_server.process()
        assert reader.get() == .75
        reader.stop()
        del reader
        gc.collect()
        audio_server.process()
        assert trigger.get() == 0
    finally:
        audio_server.stop()


def test_writer_switch_and_legacy_reader(audio_server):
    first = pyo.DataTable(8)
    second = pyo.NewTable(8 / 48000)
    signal = pyo.Sig(.25)
    position = pyo.Sig(0)
    writer = pyo.TableWrite(signal, position, first)
    legacy_reader = pyo.TableIndex(first, pyo.Sig(0))
    audio_server.start()
    try:
        audio_server.process()
        assert first.get(0) == .25
        assert legacy_reader.get() == .25
        writer.setTable(second)
        position.value = .5
        signal.value = .75
        audio_server.process()
        assert second.get(4) == .75
        assert first.get(4) == 0
        del second
        gc.collect()
        audio_server.process()
    finally:
        audio_server.stop()


def test_table_copy_and_rate_configuration(audio_server):
    source = pyo.DataTable(8, init=list(range(8)))
    target = pyo.DataTable(8)
    target[0].copy(source[0])
    assert target.getTable() == list(range(8))
    target.copyData(source, srcpos=-3, destpos=1, length=3)
    assert target.getTable() == [0, 5, 6, 7, 4, 5, 6, 7]
    target.put(.5, -1)
    assert target.get(-1) == .5
    with pytest.raises(IndexError):
        target.get(8)
    base_rate = target.getRate()
    audio_server.beginResamplingBlock(2)
    try:
        assert target.getRate() == base_rate * 2
        reader = pyo.TableRead(source, 0)
        assert reader[0].freq == 0
    finally:
        audio_server.endResamplingBlock()


def test_set_data_excludes_guard(audio_server):
    for table in (pyo.DataTable(8), pyo.HarmTable([1], size=8)):
        table[0].setData([.25, .5, .75])
        view = memoryview(table.getBuffer())
        assert len(view) == 3
        assert list(view) == [.25, .5, .75]
        reader = pyo.TableRead(table, freq=audio_server.getSamplingRate() * 3.125, loop=True).play()
        audio_server.start()
        audio_server.process()
        assert math.isfinite(reader.get())
        audio_server.stop()
        reader.stop()


def test_writer_smaller_destination_and_nonfinite_positions(audio_server):
    large = pyo.DataTable(64)
    small = pyo.DataTable(1)
    value = pyo.Sig(.5)
    pos = pyo.Sig(63)
    writer = pyo.TableWrite(value, pos, large, mode=1)
    audio_server.start()
    try:
        audio_server.process()
        assert large.get(63) == .5
        writer.setTable(small)
        pos.value = 0
        audio_server.process()
        assert small.get(0) == .5
        for invalid in (float('nan'), float('inf'), float('-inf'), 1e30):
            pos.value = invalid
            value.value = .75
            audio_server.process()
            assert small.get(0) == .5
    finally:
        audio_server.stop()


def test_owner_cycles_are_collectible(audio_server):
    gc.collect()
    before = sum(type(obj) is native.DataTable_base for obj in gc.get_objects())
    for _ in range(30):
        table = pyo.DataTable(8)
        exporter = table.getBuffer()
        view = memoryview(exporter)
        view.release()
        del view, exporter, table
    gc.collect()
    after = sum(type(obj) is native.DataTable_base for obj in gc.get_objects())
    assert after == before


def test_sndtable_bridge_and_exported_replacement(audio_server, tmp_path):
    import struct
    import wave

    path = tmp_path / 'table.wav'
    with wave.open(str(path), 'wb') as sound:
        sound.setparams((2, 2, 48000, 0, 'NONE', 'not compressed'))
        sound.writeframes(struct.pack('<' + 'hh' * 16, *([8192, -16384] * 16)))
    table = pyo.SndTable(str(path))
    reader = pyo.TableRead(table, freq=0, loop=True).play()
    legacy = pyo.Osc(pyo.DataTable(8, init=[.375] * 8), freq=0)
    view = memoryview(table.getBuffer())
    with pytest.raises(BufferError):
        table.setSound(str(path))
    assert len(view) == 16
    audio_server.start()
    try:
        audio_server.process()
        assert reader.get(all=True) == [.25, -.5]
        assert legacy.get() == .375
    finally:
        audio_server.stop()
    view.release()
    table.setSound(str(path))


def test_writer_feedback_and_reader_keep_last(audio_server):
    table = pyo.NewTable(8 / 48000, init=[.25] * 8, feedback=.5)
    signal = pyo.Sig(.5)
    position = pyo.Sig(0)
    writer = pyo.TableWrite(signal, position, table, mode=1)
    reader = pyo.TableRead(table, freq=0, loop=True).play()
    reader.setKeepLast(True)
    audio_server.start()
    try:
        audio_server.process()
        assert table.get(0) == .625
        assert reader.get() == .625
        reader.stop()
        assert reader.get() == .625
        signal.value = .25
        audio_server.process()
        # Repeated positions average all input samples since entering this position.
        assert table.get(0) == .5
        assert reader.get() == .625
        reader.setKeepLast(False)
        reader.stop()
        assert reader.get() == 0
    finally:
        audio_server.stop()


def test_multichannel_recording_and_input_replacement(audio_server):
    table = pyo.DataTable(8, chnls=2)
    inputs = pyo.Sig([.25, -.5])
    positions = pyo.Sig([0, 4])
    writer = pyo.TableWrite(inputs, positions, table, mode=1).out()
    reader = pyo.TableIndex(table, positions)
    audio_server.start()
    try:
        audio_server.process()
        assert table.getTable(all=True)[0][0] == .25
        assert table.getTable(all=True)[1][4] == -.5
        assert reader.get(all=True) == [.25, -.5]
        assert not writer.isOutputting()
        replacement = pyo.Sig([.75, .5])
        writer.setInput(replacement, fadetime=0)
        positions.value = [1, 5]
        audio_server.process()
        audio_server.process()
        # Move after the fader transition so averaging starts with the new input.
        positions.value = [2, 6]
        audio_server.process()
        assert table.getTable(all=True)[0][2] == .75
        assert table.getTable(all=True)[1][6] == .5
    finally:
        audio_server.stop()


def test_invalid_table_connections_do_not_register(audio_server):
    source = pyo.Sig(.5)
    table = pyo.DataTable(8)
    before = audio_server.getNumberOfStreams()
    with pytest.raises((TypeError, AttributeError)):
        native.TableRead_base(object())
    with pytest.raises((TypeError, AttributeError)):
        native.TableWrite_base(source[0], 0, table[0])
    with pytest.raises((TypeError, AttributeError)):
        native.TableWrite_base(source[0], source[0], object())
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


def test_reader_native_parameters_and_completion_hook(audio_server):
    table = pyo.DataTable(8, init=[.5] * 8)
    source = pyo.Sig(0)
    reader = pyo.TableRead(table, source, loop=True, mul=.5, add=.25).play()
    audio_server.start()
    try:
        audio_server.process()
        assert reader.get() == .5
        reader.setDiv(2)
        reader.setSub(.1)
        audio_server.process()
        assert reader.get() == pytest.approx(.15)
        reader.setFreq(100)
        assert reader[0].freq == 100
        reader.setFreq(source)
        assert reader[0].freq is source[0]
        with pytest.raises(ValueError):
            reader[0].setInterp(9)
    finally:
        audio_server.stop()

    calls = []

    class CompletingReader(native.TableRead_base):
        def stop(self, *args, **kwargs):
            calls.append(True)
            return super().stop(*args, **kwargs)

    completion = CompletingReader(table[0], audio_server.getSamplingRate() / 8, 0, 2, 1, 0)
    completion.play()
    audio_server.start()
    try:
        audio_server.process()
        audio_server.process()
        assert calls == [True]
        assert not completion._getStream().isPlaying()
    finally:
        audio_server.stop()


@pytest.mark.parametrize('position', [-8, -1, 0, 7])
def test_signed_indices_with_unsigned_table_size(audio_server, position):
    table = pyo.DataTable(8, init=list(range(8)))
    assert table.get(position) == position % 8
    table.put(.25, position)
    assert table.get(position) == .25
    for invalid in (-9, 8):
        with pytest.raises(IndexError):
            table.get(invalid)
        with pytest.raises(IndexError):
            table.put(.5, invalid)


@pytest.mark.parametrize('position', [-9, -8, -1, 0, 1, 8, 9])
def test_signed_rotations_with_unsigned_table_size(audio_server, position):
    values = list(range(8))
    table = pyo.DataTable(8, init=values[:])
    table.rotate(position)
    split = position % 8
    assert table.getTable() == values[split:] + values[:split]
