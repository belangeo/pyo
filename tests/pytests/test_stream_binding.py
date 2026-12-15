"""Native-only stream handles retain metadata without providing fallback DSP state."""
import gc
import importlib

import pytest


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_unbound_stream_rejected_without_registry_changes(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        bare = p.Stream()
        assert bare.getId() == -1
        assert not bare.isPlaying() and not bare.isOutputting()
        assert bare.getOutputChannel() == 0
        for method in [bare.getValue, bare.getStreamObject]:
            with pytest.raises(RuntimeError):
                method()
        count = server.getNumberOfStreams()
        with pytest.raises(ValueError):
            server._server.addStream(bare)
        assert server.getNumberOfStreams() == count
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_detached_handle_preserves_id_channel_and_rejects_registration(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual', nchnls=2).boot()
    try:
        count = server.getNumberOfStreams()
        source = p.Sig(.3).out(1)
        stream = source[0]._getStream()
        identifier = stream.getId()
        assert stream.getStreamObject() is source[0]
        assert stream.getOutputChannel() == 1
        assert stream.isPlaying() and stream.isOutputting()
        del source
        gc.collect()
        assert server.getNumberOfStreams() == count
        assert stream.getId() == identifier and stream.getOutputChannel() == 1
        assert not stream.isPlaying() and not stream.isOutputting()
        for method in [stream.getValue, stream.getStreamObject]:
            with pytest.raises(RuntimeError):
                method()
        with pytest.raises(ValueError):
            server._server.addStream(stream)
        assert server.getNumberOfStreams() == count
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_bound_streams_release_cycles_and_keep_monotonic_ids(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        count = server.getNumberOfStreams()
        source = p.Sig_base(.2)
        stream = source._getStream()
        identifier = stream.getId()
        source.value = source
        del source
        gc.collect()
        assert server.getNumberOfStreams() == count
        assert stream.getId() == identifier and not stream.isPlaying()
        replacement = p.Sig(.4)
        assert replacement[0]._getStream().getId() > identifier
        with pytest.raises(ValueError):
            server._server.changeStreamPosition(stream, replacement[0]._getStream())
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_unbound_pv_descriptor_rejected_without_fallback_metadata(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        bare = p.PVStream()

        class Provider:
            def _getPVStream(self):
                return bare

        count = server.getNumberOfStreams()
        with pytest.raises((TypeError, ValueError)):
            p.PVSynth_base(Provider())
        gc.collect()
        assert server.getNumberOfStreams() == count
    finally:
        server.shutdown()


@pytest.mark.parametrize('module', ['pyo', 'pyo64'])
def test_unbound_table_and_matrix_descriptors_rejected(module):
    p = importlib.import_module(module)
    server = p.Server(sr=8000, buffersize=16, audio='manual').boot()
    try:
        table = p.TableStream()
        matrix = p.MatrixStream()
        with pytest.raises(BufferError):
            memoryview(table)

        class TableProvider:
            def getTableStream(self):
                return table

        class MatrixProvider:
            def getMatrixStream(self):
                return matrix

        source = p.Sig(0)
        count = server.getNumberOfStreams()
        for factory in [lambda: p.TableRead_base(TableProvider()),
                        lambda: p.MatrixPointer_base(MatrixProvider(), source[0], source[0])]:
            with pytest.raises(ValueError):
                factory()
        gc.collect()
        assert server.getNumberOfStreams() == count
    finally:
        server.shutdown()
