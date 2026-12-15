"""Integration with both precision variants, isolated to avoid mixed pyo imports."""
import subprocess
import sys

import pytest


@pytest.mark.parametrize("module", ["pyo", "pyo64"])
def test_chorus_arithmetic_modes(module):
    program = r'''
import importlib, math, sys
p = importlib.import_module(sys.argv[1])
s = p.Server(audio='manual').boot().start()
try:
    source = p.Sig(.5)
    factor, offset = p.Sig(-.000001), p.Sig(.2)
    chorus = p.Chorus(source, bal=0)
    for m in range(3):
        for a in range(3):
            chorus.setMul(.7 if m == 0 else factor)
            if m == 2:
                chorus.setDiv(factor)
            chorus.setAdd(.2 if a == 0 else offset)
            if a == 2:
                chorus.setSub(offset)
            s.process()
            expected = .5 / .00001 if m == 2 else .5 * (.7 if m == 0 else -.000001)
            expected += -.2 if a == 2 else .2
            assert math.isclose(chorus.get(), expected, rel_tol=1e-6, abs_tol=1e-7)
    chorus.setMul(2); chorus.setDiv(0); chorus.setAdd(0)
    s.process()
    assert chorus.get() == 1
    chorus.setDiv(4); chorus.setSub(.2)
    s.process()
    assert math.isclose(chorus.get(), -.075, abs_tol=1e-7)
finally:
    s.stop(); s.shutdown()
'''
    result = subprocess.run(
        [sys.executable, "-c", program, module],
        capture_output=True, text=True, timeout=60,
    )
    if module == "pyo64" and "No module named 'pyo._pyo64'" in result.stderr:
        pytest.skip("double precision extension is not installed")
    assert result.returncode == 0, result.stdout + result.stderr
