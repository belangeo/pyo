"""Soundfile backend behavior and always-available WAV/SfPlayer integration."""
import gc
import math
import os
from pathlib import Path
import struct
import wave

import pytest
import pyo
from pyo.lib import _core as native


def wav_bytes(channels=1, bits=16, floating=False, cues=False):
    values = [-.5, -.25, 0, .25, .5] * channels
    tag = 3 if floating else 1
    width = bits // 8
    fmt = struct.pack('<HHIIHH', tag, channels, 48000, 48000 * channels * width, channels * width, bits)
    if floating:
        fmt += b'\0\0'
        data = struct.pack('<' + ('f' if bits == 32 else 'd') * len(values), *values)
    else:
        data = b''.join((int(value * 2**(bits-1)) + (128 if bits == 8 else 0)).to_bytes(
            width, 'little', signed=bits != 8) for value in values)
    def chunk(name, payload):
        return name + struct.pack('<I', len(payload)) + payload + b'\0' * (len(payload) % 2)
    # An odd-length unknown chunk exercises RIFF padding in both backends.
    chunks = chunk(b'fmt ', fmt) + chunk(b'JUNK', b'abc') + chunk(b'data', data)
    if cues:
        chunks += chunk(b'cue ', struct.pack('<I', 1) + struct.pack('<II4sIII', 1, 0, b'data', 0, 0, 2))
    return b'RIFF' + struct.pack('<I', len(chunks)+4) + b'WAVE' + chunks, values


@pytest.fixture
def mono_file(tmp_path):
    path = tmp_path / 'tone.wav'
    with wave.open(str(path), 'wb') as out:
        out.setparams((1, 2, 48000, 0, 'NONE', 'not compressed'))
        out.writeframes(b''.join(struct.pack('<h', (i % 16) * 1000) for i in range(1021)))
    return str(path)


@pytest.mark.parametrize('bits,floating', [(8,False),(16,False),(24,False),(32,False),(32,True),(64,True)])
def test_independent_wav_encodings(audio_server, tmp_path, bits, floating):
    data, expected = wav_bytes(bits=bits, floating=floating)
    path = tmp_path/'δ音.wav'
    path.write_bytes(data)
    info = pyo.sndinfo(str(path), raise_on_failure=True)
    assert info[0] == 5 and info[2] == 48000 and info[3] == 1
    table = pyo.SndTable(str(path))
    assert table.getTable() == expected
    player = pyo.SfPlayer(str(path), loop=True, interp=1)
    audio_server.start()
    audio_server.process()
    assert math.isfinite(player.get())


@pytest.mark.parametrize('sampletype,width', [(0,2),(1,3),(2,4),(3,4),(4,8)])
def test_shared_wav_writing(audio_server, tmp_path, sampletype, width):
    path = str(tmp_path/'output-\u03b4\u97f3.wav')
    samples = [-.5, 0, .25, .5]
    pyo.savefile(samples, path, sr=32000, channels=1, fileformat=0, sampletype=sampletype)
    info = pyo.sndinfo(path, raise_on_failure=True)
    assert info[0] == len(samples) and info[2] == 32000 and info[3] == 1
    assert pyo.SndTable(path).getTable() == pytest.approx(samples, abs=1/32768)
    raw = Path(path).read_bytes()
    assert raw[:4] == b'RIFF' and raw[8:12] == b'WAVE'
    assert struct.unpack_from('<I',raw,4)[0] + 8 == len(raw)
    cursor = 12
    while cursor < len(raw):
        name, size = raw[cursor:cursor+4], struct.unpack_from('<I',raw,cursor+4)[0]
        if name == b'data':
            assert size == len(samples)*width
            break
        cursor += 8 + size + size % 2
    else:
        pytest.fail('No data chunk')


def test_file_replacement_and_mixed_channel_expansion(audio_server, mono_file, tmp_path):
    stereo = str(tmp_path/'stereo.wav')
    pyo.savefile([[.2]*40,[-.2]*40], stereo, sr=48000, channels=2)
    player = pyo.SfPlayer([mono_file, stereo], interp=1)
    assert len(player.getBaseObjects()) == 3
    producer = player._base_players[0]
    stream = player[0]._getStream()
    with pytest.raises(ValueError):
        producer.setSound(stereo)
    assert producer.getChannels() == 1
    with pytest.raises((OSError, ValueError)):
        producer.setSound(str(tmp_path/'missing.wav'))
    producer.setSound(mono_file)
    assert player[0]._getStream() is stream
    audio_server.start()
    audio_server.process()


@pytest.mark.parametrize('speed', [math.nan, math.inf, -math.inf])
def test_invalid_control_rollback(audio_server, mono_file, speed):
    player = pyo.SfPlayer(mono_file)
    with pytest.raises(ValueError):
        player.speed = speed
    assert player.speed == 1
    with pytest.raises(ValueError):
        player.offset = speed
    assert player.offset == 0
    with pytest.raises(ValueError):
        player.interp = 5
    assert player.interp == 2
    player.loop = True
    assert player.loop is True
    player.loop = False
    assert player.loop is False


def test_completion_and_owner_lifetime(audio_server, tmp_path):
    path = str(tmp_path/'tiny.wav')
    pyo.savefile([1, .5, .25], path, sr=48000)
    player = pyo.SfPlayer(path, interp=1)
    producer = player._base_players[0]
    view = player['trig']
    second = pyo.Dummy([native.TriggerDummy_base(producer)])
    tables = [pyo.DataTable(audio_server.getBufferSize()*2) for _ in range(2)]
    rec = [pyo.TableRec(v,t,fadetime=0).play() for v,t in zip([view,second],tables)]
    audio_server.start()
    audio_server.process()
    player.speed = 0
    audio_server.process()
    assert tables[0].getTable() == tables[1].getTable()
    assert sum(tables[0].getTable()) == 1
    assert tables[0].getTable()[0] == 1
    channel = player[0]
    del player, producer
    gc.collect()
    audio_server.process()
    assert math.isfinite(channel._getStream().getValue())


def test_legacy_consumers_and_recording(audio_server, mono_file, tmp_path):
    source = pyo.Sig(.25)
    table = pyo.SndTable(mono_file)
    effect = pyo.CvlVerb(source, mono_file, size=64)
    path = str(tmp_path/'record.wav')
    recorder = pyo.Record(source, path, chnls=1, fileformat=0, sampletype=0, buffering=1)
    audio_server.start()
    for _ in range(3): audio_server.process()
    recorder.stop()
    recorder.stop()
    info = pyo.sndinfo(path, raise_on_failure=True)
    assert info[0] == 3*audio_server.getBufferSize()
    assert info[3] == 1 and table.getSize() == 1021
    assert math.isfinite(effect.get())


def test_cue_metadata_for_legacy_marker_players(audio_server, tmp_path):
    path = str(tmp_path/'cues.wav')
    data,_ = wav_bytes(cues=True)
    Path(path).write_bytes(data)
    player = pyo.SfMarkerShuffler(path)
    other = pyo.SfMarkerLooper(path)
    assert player.getMarkers() == [0,2]
    assert other.getMarkers() == [0,2]
    # Cue metadata is also characterized by the native marker-player regression suite.
    del player, other
    gc.collect()


def test_extended_backend_and_fallback_errors(audio_server, tmp_path):
    path = str(tmp_path/'extended.aif')
    if pyo.withSndfile():
        pyo.savefile([.25]*16,path,sr=48000,fileformat=1)
        player = pyo.SfPlayer(path)
        audio_server.start()
        audio_server.process()
        assert math.isfinite(player.get())
    else:
        Path(path).write_bytes(b'FORM'+b'\0'*8)
        with pytest.raises((pyo.PyoError,ValueError,OSError)):
            pyo.SfPlayer(path)
        existing = tmp_path/'untouched.aif'
        existing.write_bytes(b'sentinel')
        with pytest.raises((OSError,ValueError)):
            pyo.savefile([.25],str(existing),fileformat=1)
        assert existing.read_bytes() == b'sentinel'


def test_malformed_empty_and_channel_guards(audio_server, tmp_path):
    path = str(tmp_path/'bad.wav')
    data,_ = wav_bytes()
    for content in [b'RIFF', data[:-1], data[:4]+b'\xff'*4+data[8:]]:
        Path(path).write_bytes(content)
        with pytest.raises((ValueError,OSError)):
            native.SfPlayer_base(path)
    empty = str(tmp_path/'empty.wav')
    pyo.savefile([],empty,sr=48000)
    assert pyo.sndinfo(empty,raise_on_failure=True)[0] == 0
    with pytest.raises(ValueError):native.SfPlayer_base(empty)


def test_extensible_valid_bits_and_interleaving(audio_server, tmp_path):
    values = [[-.5, 0, .25], [.5, -.25, 0]]
    fmt = struct.pack('<HHIIHHHHI', 0xfffe, 2, 48000, 384000, 8, 32, 22, 24, 3)
    fmt += struct.pack('<I', 1) + b'\0\0\x10\0\x80\0\0\xaa\0\x38\x9b\x71'
    data = b''.join(struct.pack('<i',int(values[c][i]*2**31)) for i in range(3) for c in range(2))
    chunks = b'fmt '+struct.pack('<I',40)+fmt+b'data'+struct.pack('<I',len(data))+data
    path = tmp_path/'extensible.wav'
    path.write_bytes(b'RIFF'+struct.pack('<I',len(chunks)+4)+b'WAVE'+chunks)
    table=pyo.SndTable(str(path))
    assert table.getTable(all=True) == values
    player=pyo.SfPlayer(str(path))
    assert len(player.getBaseObjects()) == 2


def test_backend_failure_does_not_register_legacy_record(audio_server, tmp_path):
    source=pyo.Sig(0)
    before=audio_server.getNumberOfStreams()
    with pytest.raises(OSError):
        pyo.Record(source,str(tmp_path/'missing-dir'/'output.wav'))
    gc.collect()
    assert audio_server.getNumberOfStreams() == before


def test_server_record_finalization_and_repeat_stop(audio_server, tmp_path):
    source=pyo.Sine(100,mul=.1).out()
    path=str(tmp_path/'server.wav')
    audio_server.recordOptions(filename=path,fileformat=0,sampletype=0)
    audio_server.recstart()
    audio_server.start()
    audio_server.process()
    audio_server.recstop()
    audio_server.recstop()
    assert pyo.sndinfo(path,raise_on_failure=True)[0] == audio_server.getBufferSize()


@pytest.mark.skipif(os.name != 'posix' or not Path('/dev/full').exists(), reason='Requires the POSIX failing-output device')
def test_write_and_finalization_error(audio_server):
    with pytest.raises(OSError):
        pyo.savefile([.25],'/dev/full',sr=48000,fileformat=0)
