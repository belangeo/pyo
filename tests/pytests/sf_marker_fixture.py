"""Deterministic stereo WAV with interior cue offsets, shared by characterization/tests."""
import math
from pathlib import Path
import struct


def marker_wav(path, channels=2, frames=2048, cues=(256,768,1280,1792), sample_rate=44100):
    def chunk(name,payload):
        return name+struct.pack('<I',len(payload))+payload+b'\0'*(len(payload)&1)
    samples=[.3*math.sin(i*.021+c*.8)+.1*math.cos(i*.047+c) for i in range(frames) for c in range(channels)]
    fmt=struct.pack('<HHIIHH',3,channels,sample_rate,sample_rate*channels*4,channels*4,32)
    cue=struct.pack('<I',len(cues))+b''.join(struct.pack('<II4sIII',i+1,0,b'data',0,0,at) for i,at in enumerate(cues))
    data=chunk(b'fmt ',fmt)+chunk(b'cue ',cue)+chunk(b'data',struct.pack('<'+'f'*len(samples),*samples))
    Path(path).write_bytes(b'RIFF'+struct.pack('<I',len(data)+4)+b'WAVE'+data)
    return samples
