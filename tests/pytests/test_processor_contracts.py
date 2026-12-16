"""Behavioral Python integration checks for corrected native processor contracts."""
import os
from pathlib import Path
import subprocess
import sys

import pytest
import pyo


SCENARIO = r'''
import importlib
import os
from pathlib import Path
import sys

sys.path.insert(0, os.environ["PYO_TEST_PACKAGE_ROOT"])
p = importlib.import_module(sys.argv[1])
sample_rate = 8192

# After startup, an N-point average has unity gain and the exact FIR step response.
server = p.Server(sr=sample_rate, buffersize=16, audio="manual").boot()
source = p.Sig(0)
processor = p.Average(source, size=4)
table = p.DataTable(48)
recorder = p.TableRec(processor, table, fadetime=0).play()
server.start()
server.process()
source.value = 1
server.process()
server.process()
server.stop()
values = table.getTable()
expected = [0] * 16 + [.25, .5, .75] + [1] * 29
assert len(values) == len(expected)
assert all(abs(a - b) < 1e-6 for a, b in zip(values, expected)), values
server.shutdown()

# A frequency change must write its new MIDI value on that very sample.
server = p.Server(sr=sample_rate, buffersize=8, audio="manual").boot()
source = p.Sig(440)
processor = p.FToM(source)
table = p.DataTable(16)
recorder = p.TableRec(processor, table, fadetime=0).play()
server.start()
server.process()
source.value = 880
server.process()
server.stop()
values = table.getTable()
assert all(abs(a - b) < 1e-5 for a, b in zip(values, [69] * 8 + [81] * 8)), values
server.shutdown()

# A released MIDI envelope holds its final endpoint without one extra increment.
server = p.Server(sr=sample_rate, buffersize=1, audio="manual").boot()
source = p.Sig(1)
processor = p.MidiLinseg(source, [(0, 0), (8 / sample_rate, .5), (16 / sample_rate, 0)], hold=1)
table = p.DataTable(128)
recorder = p.TableRec(processor, table, fadetime=0).play()
server.start()
for i in range(128):
    if i == 64:
        source.value = 0
    server.process()
server.stop()
values = table.getTable()
assert min(values) >= -1e-6 and max(values) <= .500001, values
assert all(abs(value - .5) < 1e-6 for value in values[32:64]), values
assert all(abs(value) < 1e-6 for value in values[96:]), values
server.shutdown()

# Both triggered segment curves finish exactly at their target and hold it.
for name in ["TrigLinseg", "TrigExpseg"]:
    server = p.Server(sr=sample_rate, buffersize=1, audio="manual").boot()
    trigger = p.Trig().play()
    processor = getattr(p, name)(trigger, [(0, 0), (8 / sample_rate, 1)])
    table = p.DataTable(32)
    recorder = p.TableRec(processor, table, fadetime=0).play()
    server.start()
    for i in range(32):
        server.process()
    server.stop()
    values = table.getTable()
    assert min(values) >= -1e-6 and max(values) <= 1.000001, (name, values)
    assert all(b >= a - 1e-6 for a, b in zip(values, values[1:])), (name, values)
    assert all(abs(value - 1) < 1e-6 for value in values[16:]), (name, values)
    server.shutdown()
'''


@pytest.mark.parametrize("module", ["pyo", "pyo64"])
def test_current_processor_contracts(module):
    root = Path(pyo.__file__).resolve().parent.parent
    environment = os.environ.copy()
    environment.setdefault("PYO_TEST_PACKAGE_ROOT", str(root))
    result = subprocess.run([sys.executable, "-c", SCENARIO, module], env=environment,
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, result.stdout + result.stderr
