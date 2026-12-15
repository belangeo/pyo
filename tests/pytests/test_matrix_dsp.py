"""Native matrix storage, bilinear reading, recording, and compatibility adapters."""
import gc
import math

import pytest
import pyo
from pyo.lib import _core as native


@pytest.mark.parametrize('width,height', [(0, 1), (1, 0), (-1, 3), (2**31 - 1, 2)])
def test_invalid_dimensions(audio_server, width, height):
    with pytest.raises((ValueError, OverflowError)):
        native.NewMatrix_base(width, height)


def test_transactional_nested_data(audio_server):
    matrix = pyo.NewMatrix(2, 2, init=[[.1, .2], [.3, .4]])
    before = matrix[0].getData()
    for data in ([], [[]], [[1], [2, 3]], [[1, 2], [3, object()]], [object()]):
        with pytest.raises((ValueError, TypeError)):
            matrix[0].setData(data)
        assert matrix[0].getData() == before
    with pytest.raises(ValueError):
        matrix.replace([[1, 2, 3]])
    for x, y in [(-1, 0), (0, -1), (2, 0), (0, 2)]:
        with pytest.raises(TypeError):
            matrix.get(x, y)
        with pytest.raises(TypeError):
            matrix.put(.5, x, y)
    for bad in (float('nan'), float('inf'), float('-inf')):
        with pytest.raises(TypeError):
            matrix.getInterpolated(bad, 0.)
    assert matrix[0].getData() == before


def test_reader_follows_descriptor_and_parameters(audio_server):
    matrix = pyo.NewMatrix(2, 2, init=[[.5, .5], [.5, .5]])
    x, y = pyo.Sig(0), pyo.Sig(0)
    reader = pyo.MatrixPointer(matrix, x, y, mul=.5, add=.25)
    audio_server.start()
    try:
        audio_server.process()
        assert reader.get() == .5
        matrix[0].setData([[.75]])
        assert matrix.getSize() == (1, 1)
        audio_server.process()
        assert reader.get() == .625
        reader[0].mul = 2
        reader[0].add = -.25
        audio_server.process()
        assert reader.get() == 1.25
        for bad in (float('nan'), float('inf'), float('-inf')):
            x.value = bad
            audio_server.process()
            assert reader.get() == -.25
        x.value = 0
        reader[0].setDiv(2)
        reader[0].setSub(.125)
        audio_server.process()
        assert reader.get() == .25
        replacement = pyo.NewMatrix(1, 1, init=[[.5]])
        reader.setMatrix(replacement)
        reader.setX(y)
        reader.setY(x)
        del replacement
        gc.collect()
        audio_server.process()
        assert reader.get() == .125
    finally:
        audio_server.stop()


def test_invalid_connections_preserve_state(audio_server):
    source = pyo.Sig(0)
    matrix = pyo.NewMatrix(2, 2)
    before = audio_server.getNumberOfStreams()
    for factory in [lambda: native.MatrixPointer_base(object(), source[0], source[0]),
                    lambda: native.MatrixPointer_base(matrix[0], object(), source[0]),
                    lambda: native.MatrixRec_base(source[0], object()),
                    lambda: native.MatrixRec_base(object(), matrix[0]),
                    lambda: native.MatrixRec_base(source[0], matrix[0], -.1),
                    lambda: native.MatrixRec_base(source[0], matrix[0], 0, -1)]:
        with pytest.raises((TypeError, ValueError, AttributeError)):
            factory()
    gc.collect()
    assert audio_server.getNumberOfStreams() == before
    reader = pyo.MatrixPointer(matrix, source, source)
    with pytest.raises((TypeError, AttributeError)):
        reader[0].setX(object())
    assert reader[0].x is source[0]
    recorder = pyo.MatrixRec(source, matrix)
    with pytest.raises((TypeError, AttributeError)):
        recorder[0].setMatrix(object())
    assert recorder[0].matrix is matrix[0]


def test_matrix_stream_owner_and_collection(audio_server):
    gc.collect()
    before = sum(type(obj) is native.NewMatrix_base for obj in gc.get_objects())
    matrix = pyo.NewMatrix(1, 1, init=[[.75]])
    stream = matrix[0].getMatrixStream()
    del matrix
    gc.collect()
    assert sum(type(obj) is native.NewMatrix_base for obj in gc.get_objects()) == before + 1
    del stream
    gc.collect()
    assert sum(type(obj) is native.NewMatrix_base for obj in gc.get_objects()) == before


def test_legacy_matrix_writers_and_multichannel_reader(audio_server):
    matrix = pyo.NewMatrix(4, 2)
    source = pyo.Sig(.5)
    loop = pyo.MatrixRecLoop(source, matrix).play()
    x, y = pyo.Sig([0, .25]), pyo.Sig(0)
    reader = pyo.MatrixPointer(matrix, x, y)
    audio_server.start()
    try:
        audio_server.process()
        assert reader.get(all=True) == [.5, .5]
        loop.stop()
        first = pyo.NewMatrix(4, 2, init=[[.25] * 4] * 2)
        second = pyo.NewMatrix(4, 2, init=[[.75] * 4] * 2)
        morph = pyo.MatrixMorph(pyo.Sig(.5), matrix, [first, second]).play()
        audio_server.process()
        assert reader.get(all=True) == [.5, .5]
        morph.stop()
    finally:
        audio_server.stop()


def test_recorder_restart_shrink_and_input_replacement(audio_server):
    matrix = pyo.NewMatrix(1024, 2)
    source = pyo.Sig(.5)
    recorder = pyo.MatrixRec(source, matrix).play()
    audio_server.start()
    try:
        audio_server.process()
        assert matrix.get(1, 0) == .5
        recorder.stop()
        recorder.setInput(pyo.Sig(.75), fadetime=0)
        recorder.play()
        audio_server.process()
        # play resets recorder progress, while the shared matrix cursor resumes.
        assert matrix.get(512, 0) == 0
        assert .5 < matrix.get(513, 0) <= .75
        assert matrix.get(1023, 0) == .75
        matrix[0].setData([[0]])
        audio_server.process()
        assert matrix.getSize() == (1, 1)
        recorder.play()
        audio_server.process()
        assert math.isfinite(matrix.get(0, 0))
    finally:
        audio_server.stop()


def test_effective_rate_and_image_adapter(audio_server):
    matrix = pyo.NewMatrix(2, 1, init=[[-1, .5]])
    assert bytes(matrix[0].getImageData()) == bytes([0, 0, 0, 192, 192, 192])
    rate = matrix.getRate()
    source = pyo.Sig(0)
    audio_server.beginResamplingBlock(2)
    try:
        assert matrix.getRate() == rate * 2
        # Create matching input streams inside the block.
        coordinate = pyo.Sine(0)
        reader = pyo.MatrixPointer(matrix, coordinate, coordinate)
        recorder = pyo.MatrixRec(coordinate, matrix)
        assert reader[0].x is coordinate[0]
    finally:
        audio_server.endResamplingBlock()


def test_reader_audio_arithmetic_modes(audio_server):
    matrix = pyo.NewMatrix(1, 1, init=[[.5]])
    position, factor, offset = pyo.Sig(0), pyo.Sig(.5), pyo.Sig(.25)
    reader = pyo.MatrixPointer(matrix, position, position)
    audio_server.start()
    try:
        for mul_mode in range(3):
            for add_mode in range(3):
                if mul_mode == 0:
                    reader.setMul(2)
                    expected = 1
                elif mul_mode == 1:
                    reader.setMul(factor)
                    expected = .25
                else:
                    reader.setDiv(factor)
                    expected = 1
                if add_mode == 0:
                    reader.setAdd(.25)
                    expected += .25
                elif add_mode == 1:
                    reader.setAdd(offset)
                    expected += .25
                else:
                    reader.setSub(offset)
                    expected -= .25
                audio_server.process()
                assert reader.get() == expected
    finally:
        audio_server.stop()


def test_surviving_streams_and_trigger_owner(audio_server):
    matrix = pyo.NewMatrix(2, 2)
    source = pyo.Sig(0)
    reader = pyo.MatrixPointer(matrix, source, source)
    stream = reader[0]._getStream()
    del reader
    gc.collect()
    assert not stream.isPlaying()
    with pytest.raises(RuntimeError):
        stream.getValue()
    before = audio_server.getNumberOfStreams()
    recorder = native.MatrixRec_base(source[0], matrix[0])
    trigger = recorder._getTriggerStream()
    del recorder
    gc.collect()
    assert audio_server.getNumberOfStreams() == before + 1
    del trigger
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


def test_ifft_matrix_legacy_bridge(audio_server):
    matrix = pyo.NewMatrix(8, 2, init=[[0] * 8] * 2)
    index, phase = pyo.Sig(0), pyo.Sig(0)
    processor = pyo.IFFTMatrix(matrix, index, phase, size=16, overlaps=1)
    audio_server.start()
    try:
        audio_server.process()
        assert math.isfinite(processor.get())
        matrix[0].setData([[.25] * 4] * 3)
        audio_server.process()
        assert math.isfinite(processor.get())
    finally:
        audio_server.stop()


def test_base_recording_connection_properties(audio_server):
    matrix = pyo.NewMatrix(2, 2)
    replacement = pyo.NewMatrix(2, 2)
    first, second = pyo.Sig(.25), pyo.Sig(.75)
    recorder = native.MatrixRec_base(first[0], matrix[0])
    recorder.input = second[0]
    recorder.matrix = replacement[0]
    trigger = recorder.trig_stream
    assert recorder.input is second[0]
    assert recorder.matrix is replacement[0]
    recorder.play()
    audio_server.start()
    try:
        audio_server.process()
        assert replacement.get(1, 0) == .75
        assert matrix.get(1, 0) == 0
    finally:
        audio_server.stop()


def test_text_roundtrip_updates_live_dimensions(audio_server, tmp_path):
    matrix = pyo.NewMatrix(3, 2, init=[[1, 2, 3], [4, 5, 6]])
    path = str(tmp_path / 'matrix.txt')
    matrix.write(path)
    matrix[0].setData([[0]])
    assert matrix.getSize() == (1, 1)
    matrix.read(path)
    assert matrix.getSize() == (3, 2)
    assert matrix[0].getData() == [[1, 2, 3], [4, 5, 6]]


@pytest.mark.parametrize('width,height', [(1, 9), (9, 1), (2, 9), (9, 2)])
def test_blur_noop_dimensions(audio_server, width, height):
    values = [[float(y * width + x) for x in range(width)] for y in range(height)]
    matrix = pyo.NewMatrix(width, height, init=values)
    assert matrix[0].blur() is None
    assert matrix[0].getData() == values


def test_gaussian_blur_impulse_kernel(audio_server):
    values = [[0.] * 7 for _ in range(7)]
    values[3][3] = 1
    matrix = pyo.NewMatrix(7, 7, init=values)
    matrix.blur()
    weights = [1, 2, 1]
    expected = [[0.] * 7 for _ in range(7)]
    for y in range(3):
        for x in range(3):
            expected[y + 2][x + 2] = weights[y] * weights[x] / 16
    assert matrix[0].getData() == expected


@pytest.mark.parametrize('value', [0., .1, -.7, 1., 1e20])
def test_gaussian_blur_preserves_constants(audio_server, value):
    matrix = pyo.NewMatrix(9, 7, init=[[value] * 9 for _ in range(7)])
    expected = matrix[0].getData()
    for _ in range(20):
        matrix.blur()
        assert matrix[0].getData() == expected


def test_gaussian_blur_transpose_symmetry(audio_server):
    values = [[math.sin(x * .17 + y * .29) for x in range(11)] for y in range(7)]
    transposed = [list(row) for row in zip(*values)]
    matrix = pyo.NewMatrix(11, 7, init=values)
    transpose = pyo.NewMatrix(7, 11, init=transposed)
    for _ in range(5):
        matrix.blur()
        transpose.blur()
        actual = matrix[0].getData()
        other = transpose[0].getData()
        for y in range(7):
            for x in range(11):
                assert actual[y][x] == pytest.approx(other[x][y], rel=1e-6, abs=2e-7)
                if x in (0, 10) or y in (0, 6):
                    assert actual[y][x] == pytest.approx(values[y][x], rel=1e-6, abs=2e-7)
