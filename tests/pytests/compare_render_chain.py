"""Compare a native render_chain WAV with the equivalent Python graph.

Run from the parent repository, in separate processes for each precision:
    python tests/pytests/compare_render_chain.py pyo path/to/render_chain.wav
    python tests/pytests/compare_render_chain.py pyo64 path/to/double/render_chain.wav
"""
import ctypes, importlib, pathlib, struct, sys, wave
p=importlib.import_module(sys.argv[1])
path=pathlib.Path(sys.argv[2])
s=p.Server(sr=48000,buffersize=64,nchnls=2,audio='manual').boot()
lfo=p.Sine(freq=.3,mul=300,add=440)
carrier=p.Sine(freq=lfo,mul=.15).out(1)
chorus=p.Chorus(carrier,depth=1.5,feedback=.4,bal=.6).out(0)
s.start()
expected=bytearray()
for _ in range(1500):
    s.process()
    out=(ctypes.c_float*128).from_address(int(s.getOutputAddr(),16))
    for value in out:
        expected.extend(struct.pack('<h',int(max(-1,min(1,value))*32767)))
s.stop();s.shutdown()
with wave.open(str(path),'rb') as rendered:
    assert rendered.getnchannels()==2 and rendered.getframerate()==48000
    assert rendered.getnframes()==96000 and rendered.getsampwidth()==2
    actual=rendered.readframes(96000)
assert actual == expected, (len(actual),len(expected),sum(a!=b for a,b in zip(actual,expected)))
print(sys.argv[1]+': all 96000 stereo PCM frames match the C-only program exactly')
