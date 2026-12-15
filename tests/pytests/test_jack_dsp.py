"""Opt-in integration checks; set ASIG_TEST_JACK=1 and JACK_DEFAULT_SERVER to a dummy server."""
import os
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(os.environ.get("ASIG_TEST_JACK") != "1", reason="requires an isolated JACK dummy server")
@pytest.mark.parametrize("module", ["pyo", "pyo64"])
@pytest.mark.parametrize("scenario", ["jack_scenario.py", "jack_lifecycle_scenario.py"])
def test_jack_backend(module, scenario):
    package_root = os.environ.get("PYO_TEST_PACKAGE_ROOT", str(Path(__file__).resolve().parents[2]))
    environment = dict(os.environ, PYTHONPATH=package_root + os.pathsep + os.environ.get("PYTHONPATH", ""))
    result = subprocess.run(
        [sys.executable, str(Path(__file__).with_name(scenario)), module],
        capture_output=True, text=True, timeout=30, env=environment,
    )
    if module == "pyo64" and "No module named 'pyo._pyo64'" in result.stderr:
        pytest.skip("double precision extension is not installed")
    assert result.returncode == 0, result.stdout + result.stderr
