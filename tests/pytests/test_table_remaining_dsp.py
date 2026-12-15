"""Remaining table owners, generation, recording and descriptor lifetimes."""
import gc
import sys
import uuid

import pytest
import pyo


GENERATORS = ['HarmTable', 'ChebyTable', 'HannTable', 'SincTable', 'WinTable', 'ParaTable',
              'LinTable', 'LogTable', 'CosTable', 'CosLogTable', 'CurveTable', 'ExpTable', 'AtanTable']
POINT_TABLES = ['LinTable', 'LogTable', 'CosTable', 'CosLogTable', 'CurveTable', 'ExpTable']


@pytest.fixture(autouse=True)
def running_server(audio_server):
    audio_server.start()


@pytest.mark.parametrize('name', GENERATORS)
def test_generated_table_buffer_survives_owner_deletion(audio_server, name):
    table = getattr(pyo, name)(size=32)
    stream = table[0].getTableStream()
    view = memoryview(stream)
    reference = view.tolist()
    with pytest.raises(BufferError):
        table.setSize(64)
    del table, stream
    gc.collect()
    assert view.tolist() == reference
    view.release()
    gc.collect()


@pytest.mark.parametrize('name', GENERATORS)
def test_generated_table_checked_size(audio_server, name):
    table = getattr(pyo, name)(size=32)
    original = table.getTable()
    for size in [0, -1, 1, 2**63]:
        with pytest.raises((ValueError, OverflowError)):
            table.setSize(size)
        assert table.getTable() == original
    with pytest.raises((TypeError, AttributeError)):
        table[0].server = None


@pytest.mark.parametrize('name', POINT_TABLES)
def test_point_replacement_and_shrink_validate_before_mutation(audio_server, name):
    table = getattr(pyo, name)([(0, .2), (10, .8), (32, .5)], size=32)
    reference = table.getTable()
    for points in [[(0, .1), (0, .5)], [(0, .1), (100, .5)], [(0, .1), (32, object())]]:
        with pytest.raises((TypeError, ValueError)):
            table.replace(points)
        assert table.getTable() == reference
    with pytest.raises(ValueError):
        table.setSize(2)
    assert table.getTable() == reference


@pytest.mark.parametrize('name', ['TableRec', 'TrigTableRec', 'TablePut'])
def test_recorder_retains_destination_and_provider(audio_server, name):
    destination = pyo.NewTable(.01)
    input_signal = pyo.Sig(.5)
    trigger = pyo.Sig(1)
    arguments = {'input': input_signal, 'table': destination}
    if name == 'TrigTableRec':
        arguments['trig'] = trigger
    recorder = getattr(pyo, name)(**arguments).play()
    view = memoryview(destination[0].getTableStream())
    del destination, input_signal, trigger, arguments
    gc.collect()
    audio_server.process()
    assert any(value != 0 for value in view.tolist())
    recorder.stop()
    view.release()


@pytest.mark.parametrize('name', ['TableRec', 'TrigTableRec', 'TablePut'])
def test_recorder_table_setter_failure_preserves_destination(audio_server, name):
    destination = pyo.NewTable(.01)
    arguments = {'input': pyo.Sig(.3), 'table': destination}
    if name == 'TrigTableRec':
        arguments['trig'] = pyo.Sig(1)
    recorder = getattr(pyo, name)(**arguments).play()
    with pytest.raises((TypeError, AttributeError)):
        recorder[0].setTable(object())
    audio_server.process()
    assert any(value != 0 for value in destination.getTable())


def test_table_morph_snapshots_checked_source_connections(audio_server):
    first = pyo.DataTable(size=32, init=[.2] * 32)
    second = pyo.DataTable(size=32, init=[.8] * 32)
    destination = pyo.NewTable(32 / audio_server.getSamplingRate())
    source_list = [first[0], second[0]]
    position = pyo.Sig(.5)
    morph = pyo.TableMorph_base(position[0], destination[0], source_list)
    morph.play()
    audio_server.process()
    assert destination.getTable() == pytest.approx([.5] * 32)
    source_list[:] = [object()]
    audio_server.process()
    assert destination.getTable() == pytest.approx([.5] * 32)
    with pytest.raises((TypeError, ValueError, AttributeError)):
        morph.setSources(source_list)
    morph.setSources([second[0], second[0]])
    audio_server.process()
    assert destination.getTable() == pytest.approx([.8] * 32)


def test_pad_synth_workspace_resize_and_export(audio_server):
    table = pyo.PadSynthTable(size=128)
    view = memoryview(table[0].getTableStream())
    with pytest.raises(BufferError):
        table.setSize(256)
    table.setBaseFreq(330)
    assert any(value != 0 for value in view.tolist())
    view.release()
    table.setSize(257)
    assert table[0].getSize() == 512
    table.setSize(128)
    assert len(table.getTable()) == 128


def test_new_table_initialization_does_not_mutate_input_list(audio_server):
    initial = [.2, .4]
    table = pyo.NewTable(8 / audio_server.getSamplingRate(), init=initial)
    assert initial == [.2, .4]
    assert table.getTable() == pytest.approx([.2, .4, 0, 0, 0, 0, 0, 0])
    table.setSize(16)
    assert table.getTable()[8:] == [0] * 8


@pytest.mark.skipif(sys.platform == 'win32', reason='POSIX shared memory')
def test_shared_table_mapping_lifetime(audio_server):
    name = '/asig-table-' + uuid.uuid4().hex
    owner = pyo.SharedTable(name, True, size=32)
    borrower = pyo.SharedTable(name, False, size=32)
    owner.put(.5, 3)
    assert borrower.get(3) == .5
    view = memoryview(owner[0].getTableStream())
    del owner
    gc.collect()
    assert view[3] == .5
    borrower.put(.25, 4)
    assert view[4] == .25
    view.release()
    del borrower
    gc.collect()


def test_harmonic_conversion_retains_a_snapshot_during_reentry(audio_server):
    values = []

    class Value:
        def __float__(self):
            values.clear()
            return 1.0

    values[:] = [Value(), .5]
    table = pyo.HarmTable_base(values, 32)
    assert values == []
    assert any(value != 0 for value in table.getTable())
    table.setSize(64)
    assert table.getTable() == [0] * 64


def test_point_conversion_reentry_preserves_existing_samples(audio_server):
    table = pyo.LinTable_base([(0, 0.), (32, 1.)], 32)
    original = table.getTable()
    points = []

    class Value:
        def __float__(self):
            points.clear()
            return .5

    points[:] = [(0, Value()), (32, 1.)]
    with pytest.raises(ValueError):
        table.replace(points)
    assert table.getTable() == original
    table.replace([(0, .1), (32, .8)])
    assert table.getTable() != original


def test_empty_new_table_initialization(audio_server):
    table = pyo.NewTable_base(8 / audio_server.getSamplingRate(), [])
    assert table.getTable() == [0] * 8
