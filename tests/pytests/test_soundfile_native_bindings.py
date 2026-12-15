"""Native frame counts, file ownership and errors after soundfile bridge removal."""
import os
from pathlib import Path

import pytest
import pyo
from pyo.lib import _core as native


@pytest.mark.parametrize('channels', [1, 2, 3])
@pytest.mark.parametrize('frames', [5, 4097])
def test_table_save_uses_complete_frames_and_flushes_last_chunk(audio_server, tmp_path, channels, frames):
    values = [[((index + channel * 3) % 17 - 8) / 32 for index in range(frames)]
              for channel in range(channels)]
    table = pyo.DataTable(frames, chnls=channels, init=values[0] if channels == 1 else values)
    path = str(tmp_path / 'table.wav')
    pyo.savefileFromTable(table, path, sampletype=3)
    info = pyo.sndinfo(path, raise_on_failure=True)
    assert info[0] == frames and info[3] == channels
    assert pyo.SndTable(path).getTable(all=True) == values


def test_bad_sample_conversion_preserves_existing_file(audio_server, tmp_path):
    path = tmp_path / 'untouched.wav'
    path.write_bytes(b'sentinel')
    for values in [[[.1], [.2, .3]], [[.1], [object()]]]:
        with pytest.raises((ValueError, TypeError)):
            native.p_savefile(values, str(path), 8000, 2)
        assert path.read_bytes() == b'sentinel'


def test_failed_server_replacement_keeps_previous_recording(audio_server, tmp_path):
    path = str(tmp_path / 'original.wav')
    source = pyo.Sig([.125, -.25]).out()
    audio_server.recordOptions(filename=path, sampletype=3)
    audio_server.recstart()
    audio_server.start()
    audio_server.process()
    with pytest.raises(OSError):
        audio_server.recstart(str(tmp_path / 'missing' / 'replacement.wav'))
    audio_server.process()
    audio_server.recstop()
    audio_server.recstop()
    info = pyo.sndinfo(path, raise_on_failure=True)
    assert info[0] == 2 * audio_server.getBufferSize() and info[3] == 2
    values = pyo.SndTable(path).getTable(all=True)
    assert [values[0][-1], values[1][-1]] == pytest.approx([.125, -.25], abs=2e-6)


@pytest.mark.parametrize('direction,factor_name', [('upsamp', 'up'), ('downsamp', 'down')])
def test_resampling_failures_and_invalid_factors(audio_server, tmp_path, direction, factor_name):
    source = str(tmp_path / 'input.wav')
    output = str(tmp_path / 'output.wav')
    pyo.savefile([.25] * 17, source, sr=8000)
    convert = getattr(pyo, direction)
    for factor in [0, -1]:
        with pytest.raises(ValueError):
            convert(source, output, **{factor_name: factor})
    with pytest.raises(OSError):
        convert(str(tmp_path / 'missing.wav'), output)
    with pytest.raises(OSError):
        convert(source, str(tmp_path / 'missing' / 'output.wav'))


@pytest.mark.skipif(os.name != 'posix' or not Path('/dev/full').exists(), reason='Requires /dev/full')
def test_native_writers_report_failed_transfers_and_can_restart(audio_server, tmp_path):
    table = pyo.DataTable(8193, init=[.125] * 8193)
    with pytest.raises(OSError):
        pyo.savefileFromTable(table, '/dev/full')
    source = pyo.Sig(.125).out()
    audio_server.start()
    with pytest.raises(OSError):
        recorder = pyo.Record(source, '/dev/full', buffering=1).play()
        audio_server.process()
        recorder.stop()
    input_path = str(tmp_path / 'input.wav')
    pyo.savefile([.25] * 17, input_path, sr=8000)
    for convert in [pyo.upsamp, pyo.downsamp]:
        with pytest.raises(OSError):
            convert(input_path, '/dev/full')
    audio_server.recordOptions(filename='/dev/full')
    with pytest.raises(OSError):
        audio_server.recstart()
        audio_server.process()
        audio_server.recstop()
    path = str(tmp_path / 'recovered.wav')
    audio_server.recstart(path)
    audio_server.process()
    audio_server.recstop()
    assert pyo.sndinfo(path)[0] == audio_server.getBufferSize()


def test_offline_failed_open_raises(tmp_path):
    server = pyo.Server(sr=8000, buffersize=16, audio='offline').boot()
    try:
        source = pyo.Sig(.25).out()
        server.recordOptions(dur=.01, filename=str(tmp_path / 'missing' / 'output.wav'))
        with pytest.raises(OSError):
            server.start()
    finally:
        server.shutdown()
